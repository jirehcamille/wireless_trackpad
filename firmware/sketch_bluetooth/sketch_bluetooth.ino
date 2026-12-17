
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
static constexpr bool HORIZ_SCROLL = true;

static constexpr int MAX_FINGERS = 5;
static constexpr int TRAIL_PER_FING = 12;
static constexpr int MAX_TRAIL = MAX_FINGERS * TRAIL_PER_FING;
static constexpr int TRAIL_STEP_MS = 16;

static constexpr int TAP_MAX_MS = 250;
static constexpr int TAP_MAX_MOVE = 14;
static constexpr int DOUBLE_TAP_MS = 350;
static constexpr int SETTLE_MS = 45;
static constexpr uint8_t MAX_GESTURE_RULES = 32;
static constexpr uint8_t GESTURE_CONFIG_VERSION = 1;
static constexpr uint8_t GESTURE_CONFIG_HEADER_SIZE = 11;
static constexpr uint8_t GESTURE_CONFIG_RULE_SIZE = 8;
static constexpr uint8_t GESTURE_CONFIG_CRC_SIZE = 2;
static constexpr uint8_t GESTURE_DRIVER_MAX_POINTS = 5;
static constexpr uint8_t GESTURE_FLAGS_ALL = 0xFF;

enum GestureFlag : uint8_t {
  GestureEnabled = 1 << 0,
  ScrollingEnabled = 1 << 1,
  NaturalScrolling = 1 << 2,
  TapToClickEnabled = 1 << 3,
  SwipesEnabled = 1 << 4,
  TapsEnabled = 1 << 5,
  HoldsEnabled = 1 << 6,
  PinchesEnabled = 1 << 7,
};

enum class GestureType : uint8_t {
  Swipe = 1,
  Tap = 2,
  DoubleTap = 3,
  LongPress = 4,
  Hold = 5,
  Release = 6,
  PinchIn = 7,
  PinchOut = 8,
};

enum class GestureDirection : uint8_t {
  None = 0,
  Up = 1,
  Down = 2,
  Left = 3,
  Right = 4,
};

enum class GestureAction : uint8_t {
  Disabled = 0,
  KeyboardShortcut = 1,
  ConsumerControl = 2,
  ToggleScrolling = 3,
  SensitivityUp = 4,
  SensitivityDown = 5,
  ToggleGestures = 6,
  ToggleNaturalScrolling = 7,
  ToggleTapToClick = 8,
  SetSensitivity = 9,
};

struct GestureRule {
  uint8_t fingers;
  GestureType type;
  GestureDirection direction;
  GestureAction action;
  uint8_t modifiers;
  uint8_t keyCode;
  uint16_t parameter;
};

struct GestureConfiguration {
  uint8_t flags;
  uint8_t swipeThreshold;
  uint8_t pinchThreshold;
  uint16_t holdDurationMs;
  uint16_t doubleTapWindowMs;
  uint8_t ruleCount;
  GestureRule rules[MAX_GESTURE_RULES];
};

struct GestureTracker {
  bool active;
  bool invalid;
  bool triggered;
  bool holdFired;
  uint8_t fingers;
  uint8_t ids[MAX_FINGERS];
  int16_t startX[MAX_FINGERS];
  int16_t startY[MAX_FINGERS];
  float maximumMove;
  float startDistance;
  uint32_t startedAt;
};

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

static GestureConfiguration activeGestureConfig = {};
static portMUX_TYPE gestureConfigMux = portMUX_INITIALIZER_UNLOCKED;
static uint8_t observedFingerMask = 0;
static uint8_t gestureConfigGeneration = 0;
static bool gestureCapabilitiesDirty = true;
static bool gestureConfigChanged = false;
static GestureTracker gestureTracker = {};
static uint32_t lastGestureMs = 0;
static bool pendingMultiTap = false;
static uint8_t pendingMultiTapFingers = 0;
static uint32_t pendingMultiTapMs = 0;
static NimBLECharacteristic* gestureConfigurationCharacteristic = nullptr;
static NimBLECharacteristic* gestureCapabilitiesCharacteristic = nullptr;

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

// --------------------- Gesture configuration protocol --------------------

static GestureConfiguration snapshotGestureConfig() {
  GestureConfiguration config;
  portENTER_CRITICAL(&gestureConfigMux);
  config = activeGestureConfig;
  portEXIT_CRITICAL(&gestureConfigMux);
  return config;
}

static uint16_t gestureCrc16(const uint8_t* data, size_t length) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < length; i++) {
    crc ^= static_cast<uint16_t>(data[i]) << 8;
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 0x8000)
          ? static_cast<uint16_t>((crc << 1) ^ 0x1021)
          : static_cast<uint16_t>(crc << 1);
    }
  }
  return crc;
}

static bool isValidGestureRule(const GestureRule& rule) {
  const uint8_t type = static_cast<uint8_t>(rule.type);
  const uint8_t direction = static_cast<uint8_t>(rule.direction);
  const uint8_t action = static_cast<uint8_t>(rule.action);

  if (rule.fingers < 2 || rule.fingers > MAX_FINGERS ||
      type < static_cast<uint8_t>(GestureType::Swipe) ||
      type > static_cast<uint8_t>(GestureType::PinchOut) ||
      action > static_cast<uint8_t>(GestureAction::SetSensitivity)) {
    return false;
  }

  if (rule.type == GestureType::Swipe) {
    if (direction < static_cast<uint8_t>(GestureDirection::Up) ||
        direction > static_cast<uint8_t>(GestureDirection::Right)) {
      return false;
    }
  } else if (rule.direction != GestureDirection::None) {
    return false;
  }

  if (rule.action == GestureAction::KeyboardShortcut) {
    return (rule.modifiers & 0xE0) == 0 &&
           rule.keyCode <= 0x65 &&
           (rule.keyCode != 0 || rule.modifiers != 0) &&
           rule.parameter == 0;
  }

  if (rule.action == GestureAction::ConsumerControl) {
    return rule.modifiers == 0 && rule.keyCode == 0 &&
           rule.parameter > 0 && rule.parameter <= 0x03FF;
  }

  if (rule.action == GestureAction::SetSensitivity) {
    return rule.modifiers == 0 && rule.keyCode == 0 &&
           rule.parameter >= 500 && rule.parameter <= 3000;
  }

  return rule.modifiers == 0 && rule.keyCode == 0 &&
         rule.parameter == 0;
}

static bool decodeGestureConfiguration(
    const std::string& value,
    GestureConfiguration& config) {
  const size_t minimumLength =
      GESTURE_CONFIG_HEADER_SIZE + GESTURE_CONFIG_CRC_SIZE;
  if (value.length() < minimumLength) return false;

  const uint8_t* bytes =
      reinterpret_cast<const uint8_t*>(value.data());
  if (bytes[0] != 'W' || bytes[1] != 'T' ||
      bytes[2] != GESTURE_CONFIG_VERSION) {
    return false;
  }

  const uint8_t ruleCount = bytes[10];
  if (ruleCount > MAX_GESTURE_RULES) return false;

  const size_t expectedLength =
      minimumLength + ruleCount * GESTURE_CONFIG_RULE_SIZE;
  if (value.length() != expectedLength) return false;

  const uint16_t expectedCrc =
      static_cast<uint16_t>(bytes[expectedLength - 2]) |
      (static_cast<uint16_t>(bytes[expectedLength - 1]) << 8);
  if (gestureCrc16(bytes, expectedLength - 2) != expectedCrc) {
    return false;
  }

  GestureConfiguration candidate = {};
  candidate.flags = bytes[3];
  candidate.swipeThreshold = bytes[4];
  candidate.pinchThreshold = bytes[5];
  candidate.holdDurationMs =
      static_cast<uint16_t>(bytes[6]) |
      (static_cast<uint16_t>(bytes[7]) << 8);
  candidate.doubleTapWindowMs =
      static_cast<uint16_t>(bytes[8]) |
      (static_cast<uint16_t>(bytes[9]) << 8);
  candidate.ruleCount = ruleCount;

  if (candidate.swipeThreshold < 20 || candidate.swipeThreshold > 180 ||
      candidate.pinchThreshold < 8 || candidate.pinchThreshold > 120 ||
      candidate.holdDurationMs < 200 ||
      candidate.holdDurationMs > 2000 ||
      candidate.doubleTapWindowMs < 200 ||
      candidate.doubleTapWindowMs > 700) {
    return false;
  }

  size_t offset = GESTURE_CONFIG_HEADER_SIZE;
  for (uint8_t i = 0; i < candidate.ruleCount; i++) {
    GestureRule& rule = candidate.rules[i];
    rule.fingers = bytes[offset];
    rule.type = static_cast<GestureType>(bytes[offset + 1]);
    rule.direction = static_cast<GestureDirection>(bytes[offset + 2]);
    rule.action = static_cast<GestureAction>(bytes[offset + 3]);
    rule.modifiers = bytes[offset + 4];
    rule.keyCode = bytes[offset + 5];
    rule.parameter =
        static_cast<uint16_t>(bytes[offset + 6]) |
        (static_cast<uint16_t>(bytes[offset + 7]) << 8);
    offset += GESTURE_CONFIG_RULE_SIZE;

    if (!isValidGestureRule(rule)) return false;
    for (uint8_t previous = 0; previous < i; previous++) {
      const GestureRule& other = candidate.rules[previous];
      const bool sameGesture =
          rule.fingers == other.fingers &&
          rule.type == other.type &&
          rule.direction == other.direction;
      const bool sameHoldTrigger =
          rule.fingers == other.fingers &&
          ((rule.type == GestureType::LongPress &&
            other.type == GestureType::Hold) ||
           (rule.type == GestureType::Hold &&
            other.type == GestureType::LongPress));
      if (sameGesture || sameHoldTrigger) {
        return false;
      }
    }
  }

  config = candidate;
  return true;
}

static void addDefaultRule(
    uint8_t fingers,
    GestureDirection direction,
    uint8_t modifiers,
    uint8_t keyCode) {
  GestureRule& rule =
      activeGestureConfig.rules[activeGestureConfig.ruleCount++];
  rule = {
    fingers,
    GestureType::Swipe,
    direction,
    GestureAction::KeyboardShortcut,
    modifiers,
    keyCode,
    0
  };
}

static void initializeDefaultGestureConfig() {
  activeGestureConfig = {};
  activeGestureConfig.flags = GESTURE_FLAGS_ALL;
  activeGestureConfig.swipeThreshold = 70;
  activeGestureConfig.pinchThreshold = 28;
  activeGestureConfig.holdDurationMs = 600;
  activeGestureConfig.doubleTapWindowMs = DOUBLE_TAP_MS;
  addDefaultRule(3, GestureDirection::Up, 0x08, 0x2B);
  addDefaultRule(3, GestureDirection::Down, 0x08, 0x07);
  addDefaultRule(3, GestureDirection::Left, 0x09, 0x50);
  addDefaultRule(3, GestureDirection::Right, 0x09, 0x4F);
}

class GestureConfigurationCallback : public NimBLECharacteristicCallbacks {
public:
  void onRead(
      NimBLECharacteristic* characteristic,
      NimBLEConnInfo& connInfo
  ) override {
    const uint8_t response[] = {
      GESTURE_CONFIG_VERSION,
      0,
      gestureConfigGeneration
    };
    characteristic->setValue(response, sizeof(response));
  }

  void onWrite(
      NimBLECharacteristic* characteristic,
      NimBLEConnInfo& connInfo
  ) override {
    const std::string value = characteristic->getValue();
    GestureConfiguration candidate = {};
    const bool valid = decodeGestureConfiguration(value, candidate);
    uint8_t response[] = {
      GESTURE_CONFIG_VERSION,
      static_cast<uint8_t>(valid ? 0 : 1),
      gestureConfigGeneration
    };

    if (valid) {
      portENTER_CRITICAL(&gestureConfigMux);
      activeGestureConfig = candidate;
      gestureConfigGeneration++;
      response[2] = gestureConfigGeneration;
      gestureCapabilitiesDirty = true;
      gestureConfigChanged = true;
      portEXIT_CRITICAL(&gestureConfigMux);
      Serial.printf(
          "[GESTURE] Configuration accepted: %u rules, generation %u\n",
          candidate.ruleCount,
          gestureConfigGeneration
      );
    } else {
      Serial.printf(
          "[GESTURE] Rejected invalid configuration (%u bytes)\n",
          static_cast<unsigned>(value.length())
      );
    }

    characteristic->setValue(response, sizeof(response));
  }
};

static GestureConfigurationCallback gestureConfigurationCallback;

static void updateGestureCapabilities() {
  if (!gestureCapabilitiesCharacteristic) return;

  uint8_t capabilities[6];
  portENTER_CRITICAL(&gestureConfigMux);
  if (!gestureCapabilitiesDirty) {
    portEXIT_CRITICAL(&gestureConfigMux);
    return;
  }
  capabilities[0] = GESTURE_CONFIG_VERSION;
  capabilities[1] = GESTURE_DRIVER_MAX_POINTS;
  capabilities[2] = observedFingerMask;
  capabilities[3] = 0;
  for (uint8_t fingers = 1; fingers <= MAX_FINGERS; fingers++) {
    if (observedFingerMask & (1 << (fingers - 1))) {
      capabilities[3] = fingers;
    }
  }
  capabilities[4] = activeGestureConfig.flags;
  capabilities[5] = gestureConfigGeneration;
  gestureCapabilitiesDirty = false;
  portEXIT_CRITICAL(&gestureConfigMux);

  gestureCapabilitiesCharacteristic->setValue(
      capabilities, sizeof(capabilities)
  );
  if (!gestureCapabilitiesCharacteristic->notify()) {
    Serial.println(
        "[GESTURE] Capability notification unavailable; value remains readable"
    );
  }
}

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

  const GestureConfiguration config = snapshotGestureConfig();
  if ((config.flags & ScrollingEnabled) == 0) return;

  float sign = (config.flags & NaturalScrolling) ? 1.0f : -1.0f;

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

static bool gestureCategoryEnabled(
    const GestureConfiguration& config,
    GestureType type) {
  if ((config.flags & GestureEnabled) == 0) return false;
  if (type == GestureType::Swipe) {
    return (config.flags & SwipesEnabled) != 0;
  }
  if (type == GestureType::Tap || type == GestureType::DoubleTap) {
    return (config.flags & TapsEnabled) != 0;
  }
  if (type == GestureType::LongPress ||
      type == GestureType::Hold ||
      type == GestureType::Release) {
    return (config.flags & HoldsEnabled) != 0;
  }
  return (config.flags & PinchesEnabled) != 0;
}

static const GestureRule* findGestureRule(
    const GestureConfiguration& config,
    uint8_t fingers,
    GestureType type,
    GestureDirection direction = GestureDirection::None) {
  if (!gestureCategoryEnabled(config, type)) return nullptr;

  for (uint8_t i = 0; i < config.ruleCount; i++) {
    const GestureRule& rule = config.rules[i];
    if (rule.fingers == fingers &&
        rule.type == type &&
        rule.direction == direction &&
        rule.action != GestureAction::Disabled) {
      return &rule;
    }
  }
  return nullptr;
}

static bool hasTwoFingerSwipeRule(
    const GestureConfiguration& config) {
  if ((config.flags & (GestureEnabled | SwipesEnabled)) !=
      (GestureEnabled | SwipesEnabled)) {
    return false;
  }

  for (uint8_t i = 0; i < config.ruleCount; i++) {
    if (config.rules[i].fingers == 2 &&
        config.rules[i].type == GestureType::Swipe &&
        config.rules[i].action != GestureAction::Disabled) {
      return true;
    }
  }
  return false;
}

static void setGestureFlag(uint8_t flag, bool enabled) {
  portENTER_CRITICAL(&gestureConfigMux);
  if (enabled) {
    activeGestureConfig.flags |= flag;
  } else {
    activeGestureConfig.flags &= static_cast<uint8_t>(~flag);
  }
  gestureCapabilitiesDirty = true;
  portEXIT_CRITICAL(&gestureConfigMux);
}

static void writeSensitivityValue() {
  NimBLECharacteristic* characteristic =
      mouse.getSensitivityCharacteristic();
  if (!characteristic) return;

  char value[16];
  snprintf(value, sizeof(value), "%.3f", (double)SENSITIVITY);
  characteristic->setValue(value);
}

static void executeGestureAction(const GestureRule& rule) {
  switch (rule.action) {
    case GestureAction::KeyboardShortcut:
      if (!mouse.sendKeyboardShortcut(rule.modifiers, rule.keyCode)) {
        Serial.println("[GESTURE] Keyboard action could not be sent");
      }
      break;
    case GestureAction::ConsumerControl:
      if (!mouse.sendConsumerControl(rule.parameter)) {
        Serial.println("[GESTURE] Media action could not be sent");
      }
      break;
    case GestureAction::ToggleScrolling: {
      const GestureConfiguration config = snapshotGestureConfig();
      setGestureFlag(
          ScrollingEnabled,
          (config.flags & ScrollingEnabled) == 0
      );
      break;
    }
    case GestureAction::SensitivityUp:
      SENSITIVITY = fminf(3.0f, SENSITIVITY + 0.1f);
      writeSensitivityValue();
      break;
    case GestureAction::SensitivityDown:
      SENSITIVITY = fmaxf(0.5f, SENSITIVITY - 0.1f);
      writeSensitivityValue();
      break;
    case GestureAction::ToggleGestures: {
      const GestureConfiguration config = snapshotGestureConfig();
      setGestureFlag(
          GestureEnabled,
          (config.flags & GestureEnabled) == 0
      );
      break;
    }
    case GestureAction::ToggleNaturalScrolling: {
      const GestureConfiguration config = snapshotGestureConfig();
      setGestureFlag(
          NaturalScrolling,
          (config.flags & NaturalScrolling) == 0
      );
      break;
    }
    case GestureAction::ToggleTapToClick: {
      const GestureConfiguration config = snapshotGestureConfig();
      setGestureFlag(
          TapToClickEnabled,
          (config.flags & TapToClickEnabled) == 0
      );
      break;
    }
    case GestureAction::SetSensitivity:
      SENSITIVITY = static_cast<float>(rule.parameter) / 1000.0f;
      writeSensitivityValue();
      break;
    case GestureAction::Disabled:
      break;
  }
}

static bool dispatchGesture(
    const GestureConfiguration& config,
    uint8_t fingers,
    GestureType type,
    GestureDirection direction,
    uint32_t now) {
  const GestureRule* rule =
      findGestureRule(config, fingers, type, direction);
  if (!rule) return false;

  if (type == GestureType::Release ||
      lastGestureMs == 0 ||
      now - lastGestureMs >= 500) {
    executeGestureAction(*rule);
    lastGestureMs = now;
  }
  return true;
}

static bool hasUniqueTouchIds(
    const lgfx::touch_point_t* points,
    int count) {
  for (int i = 0; i < count; i++) {
    for (int j = i + 1; j < count; j++) {
      if (points[i].id == points[j].id) return false;
    }
  }
  return true;
}

static void startGestureTracking(
    const lgfx::touch_point_t* points,
    uint8_t count,
    uint32_t now) {
  gestureTracker = {};
  if (count < 2 || count > MAX_FINGERS ||
      !hasUniqueTouchIds(points, count)) {
    gestureTracker.invalid = true;
    return;
  }

  gestureTracker.active = true;
  gestureTracker.fingers = count;
  gestureTracker.startedAt = now;
  float distanceSum = 0;
  uint8_t pairCount = 0;
  for (uint8_t i = 0; i < count; i++) {
    gestureTracker.ids[i] = points[i].id;
    gestureTracker.startX[i] = points[i].x;
    gestureTracker.startY[i] = points[i].y;
    for (uint8_t j = 0; j < i; j++) {
      const float dx = points[i].x - points[j].x;
      const float dy = points[i].y - points[j].y;
      distanceSum += sqrtf(dx * dx + dy * dy);
      pairCount++;
    }
  }
  gestureTracker.startDistance =
      pairCount ? distanceSum / pairCount : 0;
}

static void updateObservedFingerCount(uint8_t count) {
  if (count < 1 || count > MAX_FINGERS) return;
  const uint8_t bit = 1 << (count - 1);
  portENTER_CRITICAL(&gestureConfigMux);
  if ((observedFingerMask & bit) == 0) {
    observedFingerMask |= bit;
    gestureCapabilitiesDirty = true;
  }
  portEXIT_CRITICAL(&gestureConfigMux);
}

static bool updateGestureTracking(
    const lgfx::touch_point_t* points,
    uint8_t count,
    uint32_t now,
    const GestureConfiguration& config) {
  if (!gestureTracker.active) {
    startGestureTracking(points, count, now);
    return false;
  }
  if (gestureTracker.invalid || gestureTracker.fingers != count) {
    gestureTracker.invalid = true;
    return false;
  }

  int pointIndex[MAX_FINGERS];
  float dx[MAX_FINGERS];
  float dy[MAX_FINGERS];
  float meanDx = 0;
  float meanDy = 0;
  float distanceSum = 0;
  uint8_t pairCount = 0;
  float maximumMove = 0;

  for (uint8_t i = 0; i < count; i++) {
    pointIndex[i] = -1;
    for (uint8_t j = 0; j < count; j++) {
      if (points[j].id == gestureTracker.ids[i]) {
        pointIndex[i] = j;
        break;
      }
    }
    if (pointIndex[i] < 0) {
      gestureTracker.invalid = true;
      return false;
    }

    dx[i] = points[pointIndex[i]].x - gestureTracker.startX[i];
    dy[i] = points[pointIndex[i]].y - gestureTracker.startY[i];
    meanDx += dx[i];
    meanDy += dy[i];
    maximumMove = fmaxf(maximumMove, sqrtf(dx[i] * dx[i] + dy[i] * dy[i]));

    for (uint8_t j = 0; j < i; j++) {
      const int otherIndex = pointIndex[j];
      const float pairDx =
          points[pointIndex[i]].x - points[otherIndex].x;
      const float pairDy =
          points[pointIndex[i]].y - points[otherIndex].y;
      distanceSum += sqrtf(pairDx * pairDx + pairDy * pairDy);
      pairCount++;
    }
  }
  gestureTracker.maximumMove = maximumMove;
  meanDx /= count;
  meanDy /= count;

  if (gestureTracker.triggered) return false;

  if ((config.flags & (GestureEnabled | SwipesEnabled)) ==
      (GestureEnabled | SwipesEnabled)) {
    const float threshold = config.swipeThreshold;
    const float absoluteX = fabsf(meanDx);
    const float absoluteY = fabsf(meanDy);
    if (fmaxf(absoluteX, absoluteY) >= threshold &&
        fabsf(absoluteX - absoluteY) >= threshold * 0.15f) {
      const bool horizontal = absoluteX > absoluteY;
      const float primaryMean = horizontal ? meanDx : meanDy;
      const float directionSign = primaryMean > 0 ? 1.0f : -1.0f;
      float minimumMove = 32767;
      float maximumMoveInDirection = -32768;
      float maximumCrossMove = 0;
      bool coordinated = true;

      for (uint8_t i = 0; i < count; i++) {
        const float primary =
            (horizontal ? dx[i] : dy[i]) * directionSign;
        const float cross = fabsf(horizontal ? dy[i] : dx[i]);
        if (primary < threshold * 0.55f) coordinated = false;
        minimumMove = fminf(minimumMove, primary);
        maximumMoveInDirection =
            fmaxf(maximumMoveInDirection, primary);
        maximumCrossMove = fmaxf(maximumCrossMove, cross);
      }

      if (coordinated &&
          maximumMoveInDirection - minimumMove <= threshold &&
          maximumCrossMove <= threshold) {
        GestureDirection direction;
        if (horizontal) {
          direction = directionSign < 0
              ? GestureDirection::Left
              : GestureDirection::Right;
        } else {
          direction = directionSign < 0
              ? GestureDirection::Up
              : GestureDirection::Down;
        }
        dispatchGesture(
            config, count, GestureType::Swipe, direction, now
        );
        gestureTracker.triggered = true;
        return true;
      }
    }
  }

  if ((config.flags & GestureEnabled) != 0 &&
      pairCount > 0 &&
      gestureCategoryEnabled(config, GestureType::PinchIn)) {
    const float distance =
        distanceSum / pairCount - gestureTracker.startDistance;
    if (fabsf(distance) >= config.pinchThreshold) {
      const GestureType type = distance < 0
          ? GestureType::PinchIn
          : GestureType::PinchOut;
      dispatchGesture(config, count, type, GestureDirection::None, now);
      gestureTracker.triggered = true;
      return true;
    }
  }

  if (maximumMove <= TAP_MAX_MOVE &&
      now - gestureTracker.startedAt >= config.holdDurationMs) {
    bool fired = dispatchGesture(
        config, count, GestureType::LongPress,
        GestureDirection::None, now
    );
    fired = dispatchGesture(
        config, count, GestureType::Hold,
        GestureDirection::None, now
    ) || fired;
    const bool releaseConfigured =
        findGestureRule(
            config, count, GestureType::Release
        ) != nullptr;
    if (fired || releaseConfigured) {
      gestureTracker.holdFired = true;
      gestureTracker.triggered = true;
      return true;
    }
  }

  return false;
}

static void resolvePendingMultiTap(
    uint32_t now,
    const GestureConfiguration& config) {
  if (!pendingMultiTap) return;
  if (now - pendingMultiTapMs <= config.doubleTapWindowMs) return;

  const uint8_t fingers = pendingMultiTapFingers;
  pendingMultiTap = false;
  if (!dispatchGesture(
          config, fingers, GestureType::Tap,
          GestureDirection::None, now) &&
      fingers == 2 &&
      (config.flags & TapToClickEnabled) != 0) {
    rightClick();
  }
}

static void finishGestureTracking(
    uint32_t now,
    const GestureConfiguration& config) {
  if (!gestureTracker.active || gestureTracker.invalid) {
    gestureTracker = {};
    return;
  }

  const uint8_t fingers = gestureTracker.fingers;
  const uint32_t duration = now - gestureTracker.startedAt;
  const bool wasHeld = gestureTracker.holdFired;
  const bool wasTriggered = gestureTracker.triggered;
  const float maximumMove = gestureTracker.maximumMove;
  gestureTracker = {};

  if (wasHeld) {
    dispatchGesture(
        config, fingers, GestureType::Release,
        GestureDirection::None, now
    );
    return;
  }
  if (wasTriggered ||
      duration > 300 ||
      maximumMove > TAP_MAX_MOVE ||
      fingers < 2) return;

  if (pendingMultiTap &&
      pendingMultiTapFingers == fingers &&
      now - pendingMultiTapMs <= config.doubleTapWindowMs) {
    pendingMultiTap = false;
    if (!dispatchGesture(
            config, fingers, GestureType::DoubleTap,
            GestureDirection::None, now) &&
        fingers == 2 &&
        (config.flags & TapToClickEnabled) != 0) {
      rightClick();
    }
    return;
  }

  const bool hasDoubleTap =
      findGestureRule(config, fingers, GestureType::DoubleTap) != nullptr;
  if (hasDoubleTap) {
    pendingMultiTap = true;
    pendingMultiTapFingers = fingers;
    pendingMultiTapMs = now;
    return;
  }

  if (!dispatchGesture(
          config, fingers, GestureType::Tap,
          GestureDirection::None, now) &&
      fingers == 2 &&
      (config.flags & TapToClickEnabled) != 0) {
    rightClick();
  }
}

static void endGesture(
    uint32_t now,
    const GestureConfiguration& config) {
  const uint32_t duration = now - touchStartMs;
  const bool isSingleTap =
      duration <= TAP_MAX_MS &&
      totalMove <= TAP_MAX_MOVE &&
      maxFingers == 1;

  if (dragging) {
    if (mouse.isPaired()) {
      mouse.setButton(MouseButton::Left, false);
    }
    dragging = false;
    lastTapMs = 0;
    return;
  }

  if (isSingleTap && (config.flags & TapToClickEnabled) != 0) {
    leftClick();
    lastTapMs = now;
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
  mouse.enableKeyboard();
  mouse.enableConsumerControl();
  initializeDefaultGestureConfig();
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
  gestureConfigurationCharacteristic =
      mouse.getGestureConfigurationCharacteristic();
  gestureCapabilitiesCharacteristic =
      mouse.getGestureCapabilitiesCharacteristic();

  Serial.printf(
      "[BLE DIAG] Trackpad service %s registered=%s started=%s "
      "status-characteristic=%s sensitivity-characteristic=%s\n",
      TRACKPAD_SERVICE_UUID,
      trackpadService ? "yes" : "no",
      trackpadService && trackpadService->isStarted() ? "yes" : "no",
      statusCharacteristic ? "yes" : "no",
      sensitivityDiagnosticCharacteristic ? "yes" : "no"
  );

  if (gestureConfigurationCharacteristic) {
    gestureConfigurationCharacteristic->setCallbacks(
        &gestureConfigurationCallback
    );
  }
  updateGestureCapabilities();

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

  bool configurationChanged = false;
  portENTER_CRITICAL(&gestureConfigMux);
  configurationChanged = gestureConfigChanged;
  gestureConfigChanged = false;
  portEXIT_CRITICAL(&gestureConfigMux);
  if (configurationChanged) {
    gestureTracker = {};
    pendingMultiTap = false;
  }

  const GestureConfiguration gestureConfig = snapshotGestureConfig();
  resolvePendingMultiTap(now, gestureConfig);
  if (n >= 2) {
    updateObservedFingerCount(static_cast<uint8_t>(n));
    updateGestureTracking(
        tp, static_cast<uint8_t>(n), now, gestureConfig
    );
  } else if (n == 1 && gestureTracker.active) {
    gestureTracker.invalid = true;
  } else if (n == 0) {
    finishGestureTracking(now, gestureConfig);
  }
  updateGestureCapabilities();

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
        modeText = (n == 1) ? "Move" :
                   (n == 2 && !hasTwoFingerSwipeRule(gestureConfig))
                       ? "Scroll" : "Gesture";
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

        } else if (n == 2) {
          if (hasTwoFingerSwipeRule(gestureConfig)) {
            modeText = "Gesture";
          } else {
            modeText = "Scroll";
            sendScroll(dx, dy);
          }
        } else if (n >= 3) {
          modeText = "Gesture";
        } else {
          modeText = "Multi-touch";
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
    endGesture(now, gestureConfig);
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
