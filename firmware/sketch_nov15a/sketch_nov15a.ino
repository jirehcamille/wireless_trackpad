#include <LovyanGFX.hpp>
#include "lgfx_config.h" // Your 3.2" screen configuration

LGFX tft;

/*  SERIAL PROTOCOL (one line per event, 115200 baud, CRLF terminated)
-  M,dx,dy    relative pointer move            (1 finger)
-  S,dx,dy    scroll (dy>0 = up, dx>0 = right) (2 fingers)
-  C          left click                       (1-finger tap)
-  P,L,1|0    left button down/up              (tap-and-hold / double-tap-and-hold drag)
-  P,R,1|0    right button down/up             (physical button)
 */

// ------------------------------ Pin out -----------------------------------
// Right-click button: wire one leg to GPIO 13, the other leg to GND.
// (Uses the internal pull-up, no resistor needed.)
static constexpr int PIN_BTN_RIGHT = 13;
static constexpr int DEBOUNCE_MS   = 20;

// ------------------------------ Tuning ------------------------------------
static constexpr float SENSITIVITY    = 1.4f;  // Base pointer speed
static constexpr float ACCEL          = 0.04f; // Extra gain per px/frame
static constexpr float ACCEL_MAX_SPD  = 25.0f; // Cap for acceleration
static constexpr float SCROLL_SENS    = 0.25f; // Wheel ticks per pixel
static constexpr bool  NATURAL_SCROLL = true;  // true = content follows fingers
static constexpr bool  HORIZ_SCROLL   = true;

static constexpr int   MAX_FINGERS    = 2;
static constexpr int   TRAIL_PER_FING = 12;
static constexpr int   MAX_TRAIL      = MAX_FINGERS * TRAIL_PER_FING;
static constexpr int   TRAIL_STEP_MS  = 16;    // ~60 FPS

static constexpr int   TAP_MAX_MS     = 250;   // Max duration for a single tap
static constexpr int   TAP_MAX_MOVE   = 14;    // Max finger drift (px) for a tap
static constexpr int   DOUBLE_TAP_MS  = 350;   // Window after a tap to double-click or hold-drag
static constexpr int   SETTLE_MS      = 45;    // Ignore movement when finger count changes (1 <-> 2)

// ------------------------------ State -------------------------------------
struct TrailPoint {
  int16_t  x, y;
  uint16_t color;
  uint8_t  life;
};

static TrailPoint trail[MAX_TRAIL];
static int trailHead = 0;

static int16_t  prevCircleX[MAX_FINGERS], prevCircleY[MAX_FINGERS];
static uint32_t lastFrameMs = 0;

static int      prevCount    = 0;
static float    prevCx = 0, prevCy = 0;
static uint32_t touchStartMs = 0;
static uint32_t settleUntil  = 0;
static int      maxFingers   = 0;
static float    totalMove    = 0;
static float    remX = 0, remY = 0;
static float    scrollRemX = 0, scrollRemY = 0;
static uint32_t lastTapMs    = 0;
static bool     dragging     = false;

static const char* modeText = "Ready";

// Right button debounce state
static bool     btnStable = false, btnLastRaw = false;
static uint32_t btnChangedMs = 0;

// ------------------------------ Helpers -----------------------------------
static uint16_t fadeColor(uint16_t c, uint8_t life) {
  uint16_t r = ((c >> 11) & 0x1F) * life / 255;
  uint16_t g = ((c >> 5)  & 0x3F) * life / 255;
  uint16_t b = (c & 0x1F)         * life / 255;
  return (r << 11) | (g << 5) | b;
}

static uint16_t fingerColor(int n) {
  return (n >= 2) ? TFT_GREEN : TFT_CYAN;
}

static void drawHeader(int n, int x, int y) {
  tft.fillRect(0, 0, tft.width(), 32, TFT_NAVY);
  tft.setTextSize(2);
  tft.setTextColor(btnStable ? TFT_YELLOW : TFT_WHITE, TFT_NAVY);
  tft.setCursor(10, 8);
  if (n > 0) {
    tft.printf("%s X:%-3d Y:%-3d", modeText, x, y);
  } else {
    tft.print(btnStable ? "Trackpad | R-Click" : "Trackpad | Ready");
  }
}

static bool pollRightButton(uint32_t now) {
  bool changed = false;
  bool raw = (digitalRead(PIN_BTN_RIGHT) == LOW);
  if (raw != btnLastRaw) {
    btnLastRaw = raw;
    btnChangedMs = now;
  } else if (raw != btnStable && (now - btnChangedMs) >= DEBOUNCE_MS) {
    btnStable = raw;
    Serial.printf("P,R,%d\r\n", raw ? 1 : 0);
    changed = true;
  }
  return changed;
}

static void sendPointerMove(float dx, float dy) {
  float speed = sqrtf(dx * dx + dy * dy);
  float gain  = SENSITIVITY * (1.0f + ACCEL * fminf(speed, ACCEL_MAX_SPD));
  remX += dx * gain;
  remY += dy * gain;
  int mx = (int)remX;
  int my = (int)remY;
  if (mx != 0 || my != 0) {
    remX -= mx;
    remY -= my;
    Serial.printf("M,%d,%d\r\n", mx, my);
  }
}

static void sendScroll(float dx, float dy) {
  float sign = NATURAL_SCROLL ? 1.0f : -1.0f;
  scrollRemY += dy * SCROLL_SENS * sign;
  if (HORIZ_SCROLL) scrollRemX += -dx * SCROLL_SENS * sign;
  int sy = (int)scrollRemY;
  int sx = (int)scrollRemX;
  if (sx != 0 || sy != 0) {
    scrollRemX -= sx;
    scrollRemY -= sy;
    Serial.printf("S,%d,%d\r\n", sx, sy);
  }
}

static void endGesture(uint32_t now) {
  bool isQuickTap = (now - touchStartMs) <= TAP_MAX_MS &&
                    totalMove <= TAP_MAX_MOVE &&
                    maxFingers == 1;

  if (dragging) {
    Serial.println("P,L,0");
    dragging = false;
    // Keep lastTapMs armed if this was a quick double-click so a 3rd touch-and-hold can also drag
    lastTapMs = isQuickTap ? now : 0;
    return;
  }

  // Only a quick 1-finger tap clicks; 2-finger touches are scroll-only
  if (isQuickTap) {
    Serial.println("C");
    lastTapMs = now;
  } else {
    lastTapMs = 0;
  }
}

// ------------------------------ Arduino -----------------------------------
void setup() {
  Serial.begin(115200);
  delay(50);

  pinMode(PIN_BTN_RIGHT, INPUT_PULLUP);

  tft.init();
  tft.setBrightness(255);
  tft.fillScreen(TFT_BLACK);

  for (int i = 0; i < MAX_TRAIL; i++) trail[i].life = 0;
  for (int i = 0; i < MAX_FINGERS; i++) prevCircleX[i] = -1;

  drawHeader(0, 0, 0);
}

void loop() {
  uint32_t now = millis();

  bool btnChanged = pollRightButton(now); // every loop, for accurate debounce

  if (now - lastFrameMs < TRAIL_STEP_MS) return;
  lastFrameMs = now;

  lgfx::touch_point_t tp[MAX_FINGERS];
  int n = tft.getTouch(tp, MAX_FINGERS);
  if (n < 0) n = 0;
  if (n > MAX_FINGERS) n = MAX_FINGERS;

  float cx = 0, cy = 0;
  for (int i = 0; i < n; i++) { cx += tp[i].x; cy += tp[i].y; }
  if (n > 0) { cx /= n; cy /= n; }

  // 1. Erase previous circles and decay trail
  for (int i = 0; i < MAX_FINGERS; i++) {
    if (prevCircleX[i] >= 0) {
      tft.fillCircle(prevCircleX[i], prevCircleY[i], 12, TFT_BLACK);
      prevCircleX[i] = -1;
    }
  }
  for (int i = 0; i < MAX_TRAIL; i++) {
    if (trail[i].life > 0) {
      int oldRadius = map(trail[i].life, 0, 255, 1, 8);
      tft.fillCircle(trail[i].x, trail[i].y, oldRadius + 1, TFT_BLACK);
      trail[i].life = (trail[i].life > 12) ? trail[i].life - 12 : 0;
    }
  }

  // 2. Gestures
  if (n > 0) {
    if (prevCount == 0) {
      touchStartMs = now;
      prevCx = cx;
      prevCy = cy;
      maxFingers = n;
      totalMove = 0;
      remX = remY = scrollRemX = scrollRemY = 0;
      settleUntil = now; // Immediate response on initial touch-down

      // Tap (or double-tap), then touch & hold = drag
      if (n == 1 && lastTapMs && (now - lastTapMs) <= DOUBLE_TAP_MS) {
        dragging = true;
        modeText = "Drag";
        Serial.println("P,L,1");
      } else {
        lastTapMs = 0;
        modeText = (n == 1) ? "Move" : "Scroll";
      }
    } else if (n != prevCount) {
      // Finger added/removed: re-anchor so nothing jumps
      prevCx = cx;
      prevCy = cy;
      if (n > maxFingers) maxFingers = n;
      settleUntil = now + SETTLE_MS;
      scrollRemX = scrollRemY = 0;
    } else {
      float dx = cx - prevCx;
      float dy = cy - prevCy;
      prevCx = cx;
      prevCy = cy;

      if (now >= settleUntil && (dx != 0 || dy != 0)) {
        totalMove += fabsf(dx) + fabsf(dy);
        if (n == 1) {
          modeText = dragging ? "Drag" : "Move";
          sendPointerMove(dx, dy);
        } else {
          modeText = "Scroll";
          sendScroll(dx, dy);
        }
      }
    }

    uint16_t col = fingerColor(n);
    for (int i = 0; i < n; i++) {
      int16_t y = (tp[i].y < 32) ? 32 : tp[i].y;
      trail[trailHead] = { (int16_t)tp[i].x, y, col, 255 };
      trailHead = (trailHead + 1) % MAX_TRAIL;
    }

  } else if (prevCount > 0) {
    endGesture(now);
    modeText = "Ready";
  }

  // 3. Draw trail
  for (int i = 0; i < MAX_TRAIL; i++) {
    if (trail[i].life > 0) {
      int radius = map(trail[i].life, 0, 255, 1, 8);
      tft.fillCircle(trail[i].x, trail[i].y, radius, fadeColor(trail[i].color, trail[i].life));
    }
  }

  // 4. Active circles
  for (int i = 0; i < n; i++) {
    int16_t x = tp[i].x;
    int16_t y = (tp[i].y < 32) ? 32 : tp[i].y;
    tft.fillCircle(x, y, 10, TFT_WHITE);
    tft.drawCircle(x, y, 12, fingerColor(n));
    prevCircleX[i] = x;
    prevCircleY[i] = y;
  }

  // 5. Header (also refreshes when the right button changes)
  static int lastN = -1;
  static const char* lastMode = nullptr;
  static int lastHX = -1, lastHY = -1;
  if (btnChanged || n != lastN || modeText != lastMode ||
      (n > 0 && ((int)cx != lastHX || (int)cy != lastHY))) {
    drawHeader(n, (int)cx, (int)cy);
    lastN = n;
    lastMode = modeText;
    lastHX = (int)cx;
    lastHY = (int)cy;
  }

  prevCount = n;
}
