
#include <LovyanGFX.hpp>
#include "lgfx_config.h"
#include <HijelHID_BLEMouse.h>
#include <NimBLEDevice.h>
#include <math.h>
#include <stdlib.h>
#include <vector>

LGFX tft;

// -------------------------- Bluetooth HID -------------------------------
HijelBLEMouse mouse("ESP32_Trackpad", "ESP32", 100, 5, true);
static constexpr char TRACKPAD_SERVICE_UUID[] =
    "12345678-1234-1234-1234-1234567890AB";
static constexpr uint32_t BLE_DIAGNOSTIC_INTERVAL_MS = 250;

// ------------------------------ Pin out ----------------------------------
static constexpr int PIN_BTN_LEFT = 35;
static constexpr int PIN_BTN_RIGHT = 13;
static constexpr int DEBOUNCE_MS = 20;

// ------------------------------ Tuning -----------------------------------
static volatile float SENSITIVITY = 1.4f;
static constexpr float ACCEL = 0.04f;
static constexpr float ACCEL_MAX_SPD = 25.0f;
static constexpr float SCROLL_SENS = 0.25f;
static constexpr bool NATURAL_SCROLL = true;
static constexpr bool HORIZ_SCROLL = true;

static constexpr int MAX_FINGERS = 2;
static constexpr int TRAIL_PER_FING = 12;
static constexpr int MAX_TRAIL = MAX_FINGERS * TRAIL_PER_FING;
static constexpr int TRAIL_STEP_MS = 16;

static constexpr int TAP_MAX_MS = 250;
static constexpr int TWO_FINGER_TAP_MAX_MS = 300;
static constexpr int TAP_MAX_MOVE = 14;
static constexpr int DOUBLE_TAP_MS = 350;
static constexpr int SETTLE_MS = 45;

// ------------------------------ State ------------------------------------
struct TrailPoint {
  int16_t x, y;
  uint16_t color;
  uint8_t life;
};

static TrailPoint trail[MAX_TRAIL];
static int trailHead = 0;

static int16_t prevCircleX[MAX_FINGERS], prevCircleY[MAX_FINGERS];
static uint32_t lastFrameMs = 0;

static int prevCount = 0;
static float prevCx = 0, prevCy = 0;
static uint32_t touchStartMs = 0;
static uint32_t settleUntil = 0;
static int maxFingers = 0;
static float totalMove = 0;

static float remX = 0, remY = 0;
static float scrollRemX = 0, scrollRemY = 0;

static uint32_t lastTapMs = 0;
static bool dragging = false;

static const char* modeText = "Ready";

// ------------------------- Physical Buttons ------------------------------

struct ButtonState {
  int pin;
  MouseButton button;
  bool stable;
  bool lastRaw;
  uint32_t changedMs;
};

static ButtonState btnLeft = {
  PIN_BTN_LEFT, MouseButton::Left, false, false, 0
};

static ButtonState btnRight = {
  PIN_BTN_RIGHT, MouseButton::Right, false, false, 0
};

static int logBluetoothGapDiagnostic(ble_gap_event* event, void*) {
  if (event && event->type == BLE_GAP_EVENT_ADV_COMPLETE) {
    Serial.printf(
        "[BLE DIAG] Advertising stop event, reason=%d\n",
        event->adv_complete.reason
    );
  }

  return 0;
}

static void logBluetoothDiagnostics(uint32_t now) {
  static uint32_t lastLogMs = 0;
  static bool peerSnapshotInitialized = false;
  static std::vector<uint16_t> previousPeerHandles;
  static bool hidStateInitialized = false;
  static bool previousHidPaired = false;
  static bool advertisingStateInitialized = false;
  static bool previousAdvertisingState = false;

  if (now - lastLogMs < BLE_DIAGNOSTIC_INTERVAL_MS) return;
  lastLogMs = now;

  NimBLEServer* server = mouse.getServer();
  if (!server) return;

  const std::vector<uint16_t> peerHandles = server->getPeerDevices();
  const uint8_t activePeerCount = server->getConnectedCount();
  if (!peerSnapshotInitialized || peerHandles != previousPeerHandles) {
    Serial.printf(
        "[BLE DIAG] Active peers=%u handles=",
        static_cast<unsigned>(activePeerCount)
    );

    if (peerHandles.empty()) {
      Serial.print("none");
    } else {
      for (size_t i = 0; i < peerHandles.size(); ++i) {
        Serial.printf(
            "%s0x%04X",
            i == 0 ? "" : ",",
            static_cast<unsigned>(peerHandles[i])
        );
      }
    }

    Serial.println();
    previousPeerHandles = peerHandles;
    peerSnapshotInitialized = true;
  }

  const bool hidPaired = mouse.isPaired();
  if (!hidStateInitialized || hidPaired != previousHidPaired) {
    Serial.printf(
        "[BLE DIAG] HID peer identified=%s\n",
        hidPaired ? "yes" : "no"
    );
    previousHidPaired = hidPaired;
    hidStateInitialized = true;
  }

  NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
  if (advertising) {
    const bool advertisingNow = advertising->isAdvertising();
    if (
        !advertisingStateInitialized ||
        advertisingNow != previousAdvertisingState
    ) {
      Serial.printf(
          "[BLE DIAG] Advertising %s (active peers=%u)\n",
          advertisingNow ? "started" : "stopped",
          static_cast<unsigned>(activePeerCount)
      );
      previousAdvertisingState = advertisingNow;
      advertisingStateInitialized = true;
    }
  }
}

// ---------------- CUSTOM GATT SENSITIVITY -------------------------------

class SensitivityCallback : public NimBLECharacteristicCallbacks {
public:

  void onRead(
      NimBLECharacteristic* characteristic,
      NimBLEConnInfo& connInfo
  ) override {

    char value[16];

    snprintf(
        value,
        sizeof(value),
        "%.9g",
        (double)SENSITIVITY
    );

    characteristic->setValue(value);

    Serial.printf(
        "Sensitivity read: %s\n",
        value
    );
  }
  
  void onWrite(
      NimBLECharacteristic* characteristic,
      NimBLEConnInfo& connInfo
  ) override {

    std::string value = characteristic->getValue();

    float newSensitivity = 0.0f;
    bool valid = !value.empty() && value.length() <= 16;

    if (valid) {
      const char* input = value.c_str();
      const char first = input[0];
      const bool startsWithWhitespace =
          first == ' ' || first == '\t' || first == '\n' ||
          first == '\r' || first == '\f' || first == '\v';
      char* endPtr = nullptr;

      if (!startsWithWhitespace) {
        newSensitivity = strtof(input, &endPtr);
        valid = endPtr != input &&
                endPtr == input + value.length() &&
                isfinite(newSensitivity) &&
                newSensitivity >= 0.5f &&
                newSensitivity <= 3.0f;
      } else {
        valid = false;
      }
    }

    if (!valid) {
      Serial.println("Invalid sensitivity value");

      char currentValue[16];
      snprintf(currentValue, sizeof(currentValue), "%.9g",
               (double)SENSITIVITY);
      characteristic->setValue(
          std::string(currentValue)
      );

      Serial.printf(
          "Sensitivity restored to: %s\n",
          currentValue
      );

      return;
    }

    SENSITIVITY = newSensitivity;

    Serial.printf(
        "Sensitivity updated: %.2f\n",
        (float)SENSITIVITY
    );

    characteristic->setValue(value);
  }
};

static SensitivityCallback sensitivityCallback;

// ------------------------------ Helpers ----------------------------------

static uint16_t fadeColor(uint16_t c, uint8_t life) {
  uint16_t r = ((c >> 11) & 0x1F) * life / 255;
  uint16_t g = ((c >> 5) & 0x3F) * life / 255;
  uint16_t b = (c & 0x1F) * life / 255;
  return (r << 11) | (g << 5) | b;
}

static uint16_t fingerColor(int n) {
  return (n >= 2) ? TFT_GREEN : TFT_CYAN;
}

static void drawHeader(int n, int x, int y) {
  tft.fillRect(0, 0, tft.width(), 32, TFT_NAVY);
  tft.setTextSize(2);

  bool anyBtn = btnLeft.stable || btnRight.stable;
  tft.setTextColor(anyBtn ? TFT_YELLOW : TFT_WHITE, TFT_NAVY);
  tft.setCursor(10, 8);

  if (n > 0) {
    tft.printf("%s X:%-3d Y:%-3d", modeText, x, y);
  } else if (!mouse.isPaired()) {
    tft.print("BT Mouse | Waiting");
  } else if (btnLeft.stable && btnRight.stable) {
    tft.print("BT Mouse | L+R Click");
  } else if (btnLeft.stable) {
    tft.print("BT Mouse | L-Click");
  } else if (btnRight.stable) {
    tft.print("BT Mouse | R-Click");
  } else {
    tft.print("BT Mouse | Ready");
  }
}

// ------------------------- Bluetooth Functions --------------------------

static void sendPointerMove(float dx, float dy) {
  if (!mouse.isPaired()) return;

  float speed = sqrtf(dx * dx + dy * dy);
  float gain = SENSITIVITY *
               (1.0f + ACCEL * fminf(speed, ACCEL_MAX_SPD));

  remX += dx * gain;
  remY += dy * gain;

  int mx = (int)remX;
  int my = (int)remY;

  remX -= mx;
  remY -= my;

  while (mx != 0 || my != 0) {
    int sx = constrain(mx, -127, 127);
    int sy = constrain(my, -127, 127);

    mouse.move(sx, sy);

    mx -= sx;
    my -= sy;
  }
}

static void sendScroll(float dx, float dy) {
  if (!mouse.isPaired()) return;

  float sign = NATURAL_SCROLL ? 1.0f : -1.0f;

  scrollRemY += dy * SCROLL_SENS * sign;

  if (HORIZ_SCROLL) {
    scrollRemX += -dx * SCROLL_SENS * sign;
  }

  int sy = (int)scrollRemY;
  int sx = (int)scrollRemX;

  scrollRemY -= sy;
  scrollRemX -= sx;

  while (sy != 0) {
    int amount = constrain(sy, -127, 127);
    mouse.addScroll(amount);
    sy -= amount;
  }

  while (sx != 0) {
    int amount = constrain(sx, -127, 127);
    mouse.addScrollH(amount);
    sx -= amount;
  }
}

static void leftClick() {
  if (!mouse.isPaired()) return;

  mouse.setButton(MouseButton::Left, true);
  delay(20);
  mouse.setButton(MouseButton::Left, false);
}

static void rightClick() {
  if (!mouse.isPaired()) return;

  mouse.setButton(MouseButton::Right, true);
  delay(20);
  mouse.setButton(MouseButton::Right, false);
}

static bool pollButton(ButtonState& btn, uint32_t now) {
  bool changed = false;
  bool raw = (digitalRead(btn.pin) == LOW);

  if (raw != btn.lastRaw) {
    btn.lastRaw = raw;
    btn.changedMs = now;

  } else if (raw != btn.stable &&
             (now - btn.changedMs) >= DEBOUNCE_MS) {

    btn.stable = raw;

    if (mouse.isPaired()) {
      mouse.setButton(btn.button, raw);
    }

    changed = true;
  }

  return changed;
}

// -------------------------- Gesture Handling -----------------------------

static void endGesture(uint32_t now) {
  uint32_t duration = now - touchStartMs;

  bool isSingleTap =
    duration <= TAP_MAX_MS &&
    totalMove <= TAP_MAX_MOVE &&
    maxFingers == 1;

  bool isTwoFingerTap =
    duration <= TWO_FINGER_TAP_MAX_MS &&
    totalMove <= TAP_MAX_MOVE &&
    maxFingers == 2;

  if (dragging) {
    if (mouse.isPaired()) {
      mouse.setButton(MouseButton::Left, false);
    }

    dragging = false;
    lastTapMs = 0;
    return;
  }

  if (isSingleTap) {
    leftClick();
    lastTapMs = now;

  } else if (isTwoFingerTap) {
    rightClick();
    lastTapMs = 0;

  } else {
    lastTapMs = 0;
  }
}

// ------------------------------ Arduino ----------------------------------

void setup() {
  Serial.begin(115200);

  // INITIALIZE DISPLAY FIRST
  tft.init();
  tft.setBrightness(255);
  tft.fillScreen(TFT_BLACK);

  // START BLUETOOTH
  mouse.setLogLevel(HIDLogLevel::Normal);
  Serial.println("[BLE DIAG] BEFORE mouse.begin()");
  mouse.begin();
  Serial.println("[BLE DIAG] AFTER mouse.begin()");
  if (!NimBLEDevice::setCustomGapHandler(logBluetoothGapDiagnostic)) {
    Serial.println("[BLE DIAG] Unable to register GAP diagnostic listener");
  }

  NimBLEServer* server = mouse.getServer();
  NimBLEService* trackpadService =
      server ? server->getServiceByUUID(TRACKPAD_SERVICE_UUID) : nullptr;
  NimBLECharacteristic* statusCharacteristic =
      trackpadService
          ? trackpadService->getCharacteristic(
                "12345678-1234-1234-1234-1234567890AC"
            )
          : nullptr;
  NimBLECharacteristic* sensitivityDiagnosticCharacteristic =
      trackpadService
          ? trackpadService->getCharacteristic(
                "12345678-1234-1234-1234-1234567890AD"
            )
          : nullptr;

  Serial.printf(
      "[BLE DIAG] Trackpad service %s registered=%s started=%s "
      "status-characteristic=%s sensitivity-characteristic=%s\n",
      TRACKPAD_SERVICE_UUID,
      trackpadService ? "yes" : "no",
      trackpadService && trackpadService->isStarted() ? "yes" : "no",
      statusCharacteristic ? "yes" : "no",
      sensitivityDiagnosticCharacteristic ? "yes" : "no"
  );

  // ATTACH CALLBACK TO PRE-REGISTERED CHARACTERISTIC
  NimBLECharacteristic* sensitivityCharacteristic =
      mouse.getSensitivityCharacteristic();

  if (sensitivityCharacteristic != nullptr) {
    sensitivityCharacteristic->setCallbacks(
        &sensitivityCallback
    );

    Serial.println("Sensitivity GATT characteristic ready!");
  } else {
    Serial.println("ERROR: Sensitivity characteristic not found!");
  }

  // INITIALIZE PHYSICAL BUTTONS
  // GPIO 35 requires an external pull-up resistor to 3.3V
  pinMode(PIN_BTN_LEFT, INPUT);
  pinMode(PIN_BTN_RIGHT, INPUT_PULLUP);

  for (int i = 0; i < MAX_TRAIL; i++) {
    trail[i].life = 0;
  }

  for (int i = 0; i < MAX_FINGERS; i++) {
    prevCircleX[i] = -1;
  }

  drawHeader(0, 0, 0);
}

void loop() {
  uint32_t now = millis();
  logBluetoothDiagnostics(now);

  bool leftChanged = pollButton(btnLeft, now);
  bool rightChanged = pollButton(btnRight, now);
  bool btnChanged = leftChanged || rightChanged;

  if (now - lastFrameMs < TRAIL_STEP_MS) return;

  lastFrameMs = now;

  // Read touchscreen
  lgfx::touch_point_t tp[MAX_FINGERS];

  int n = tft.getTouch(tp, MAX_FINGERS);

  if (n < 0) n = 0;
  if (n > MAX_FINGERS) n = MAX_FINGERS;

  float cx = 0, cy = 0;

  for (int i = 0; i < n; i++) {
    cx += tp[i].x;
    cy += tp[i].y;
  }

  if (n > 0) {
    cx /= n;
    cy /= n;
  }

  // 1. Erase previous circles and decay trail
  for (int i = 0; i < MAX_FINGERS; i++) {
    if (prevCircleX[i] >= 0) {
      tft.fillCircle(
        prevCircleX[i],
        prevCircleY[i],
        12,
        TFT_BLACK
      );

      prevCircleX[i] = -1;
    }
  }

  for (int i = 0; i < MAX_TRAIL; i++) {
    if (trail[i].life > 0) {
      int oldRadius = map(
        trail[i].life, 0, 255, 1, 8
      );

      tft.fillCircle(
        trail[i].x,
        trail[i].y,
        oldRadius + 1,
        TFT_BLACK
      );

      trail[i].life =
        (trail[i].life > 12) ?
        trail[i].life - 12 : 0;
    }
  }

  // 2. Gesture detection
  if (n > 0) {
    if (prevCount == 0) {
      touchStartMs = now;

      prevCx = cx;
      prevCy = cy;

      maxFingers = n;
      totalMove = 0;

      remX = remY = 0;
      scrollRemX = scrollRemY = 0;

      settleUntil = now;

      // Double tap and hold = drag
      if (n == 1 &&
          lastTapMs &&
          (now - lastTapMs) <= DOUBLE_TAP_MS) {

        dragging = true;
        modeText = "Drag";

        if (mouse.isPaired()) {
          mouse.setButton(MouseButton::Left, true);
        }

      } else {
        lastTapMs = 0;
        modeText = (n == 1) ? "Move" : "Scroll";
      }

    } else if (n != prevCount) {
      // Finger count changed: re-anchor
      prevCx = cx;
      prevCy = cy;

      if (n > maxFingers) {
        maxFingers = n;
      }

      if (n >= 2 && dragging) {
        dragging = false;

        if (mouse.isPaired()) {
          mouse.setButton(MouseButton::Left, false);
        }
      }

      settleUntil = now + SETTLE_MS;

      scrollRemX = scrollRemY = 0;

    } else {
      float dx = cx - prevCx;
      float dy = cy - prevCy;

      prevCx = cx;
      prevCy = cy;

      if (now >= settleUntil &&
          (dx != 0 || dy != 0)) {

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

    // 3. Finger trail
    uint16_t col = fingerColor(n);

    for (int i = 0; i < n; i++) {
      int16_t y = (tp[i].y < 32) ? 32 : tp[i].y;

      trail[trailHead] = {
        (int16_t)tp[i].x,
        y,
        col,
        255
      };

      trailHead = (trailHead + 1) % MAX_TRAIL;
    }

  } else if (prevCount > 0) {
    endGesture(now);
    modeText = "Ready";
  }

  // 4. Draw trail
  for (int i = 0; i < MAX_TRAIL; i++) {
    if (trail[i].life > 0) {
      int radius = map(
        trail[i].life, 0, 255, 1, 8
      );

      tft.fillCircle(
        trail[i].x,
        trail[i].y,
        radius,
        fadeColor(trail[i].color, trail[i].life)
      );
    }
  }

  // 5. Active finger circles
  for (int i = 0; i < n; i++) {
    int16_t x = tp[i].x;
    int16_t y = (tp[i].y < 32) ? 32 : tp[i].y;

    tft.fillCircle(x, y, 10, TFT_WHITE);
    tft.drawCircle(x, y, 12, fingerColor(n));

    prevCircleX[i] = x;
    prevCircleY[i] = y;
  }

  // 6. Refresh header
  static int lastN = -1;
  static const char* lastMode = nullptr;
  static int lastHX = -1;
  static int lastHY = -1;
  static bool lastPaired = false;

  bool paired = mouse.isPaired();

  if (btnChanged ||
      n != lastN ||
      modeText != lastMode ||
      paired != lastPaired ||
      (n > 0 &&
       ((int)cx != lastHX || (int)cy != lastHY))) {

    drawHeader(n, (int)cx, (int)cy);

    lastN = n;
    lastMode = modeText;
    lastHX = (int)cx;
    lastHY = (int)cy;
    lastPaired = paired;
  }

  prevCount = n;
}
