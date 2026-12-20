
#include <LovyanGFX.hpp>
#include "lgfx_config.h"
#include <HijelHID_BLEMouse.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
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

// Battery: single-cell LiPo, 100k/100k divider, GPIO36 (VP, ADC1).
static constexpr int PIN_BATTERY = 36;
static constexpr uint32_t BATTERY_INTERVAL_MS = 5000;
static constexpr int BATTERY_LOW_PERCENT = 20;
static constexpr int BATTERY_CRITICAL_PERCENT = 10;
static uint32_t filteredBatteryMv = 0;
static int batteryPercent = -1;
static uint32_t lastBatteryMs = 0;
static_assert(PIN_BATTERY != TOUCH_INT && PIN_BATTERY != PIN_BTN_LEFT &&
              PIN_BATTERY != PIN_BTN_RIGHT, "Battery pin conflict");
static constexpr int DEBOUNCE_MS = 20;
// Enable only after physical buttons are wired, including GPIO35 external pull-up.
static constexpr bool PHYSICAL_BUTTONS_ENABLED = false;

// ------------------------------ Tuning -----------------------------------
static volatile float SENSITIVITY = 1.4f;
static constexpr float ACCEL = 0.04f;
static constexpr float ACCEL_MAX_SPD = 25.0f;
static constexpr float SCROLL_SENS = 0.25f;
static constexpr bool HORIZ_SCROLL = true;

static constexpr int MAX_FINGERS = 2;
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
static constexpr uint8_t GESTURE_DRIVER_MAX_POINTS = MAX_FINGERS;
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
  LeftClick = 10,
  RightClick = 11,
  DoubleClick = 12,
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
static bool pendingSingleTap = false;
static uint32_t pendingSingleTapMs = 0;
static NimBLECharacteristic* gestureConfigurationCharacteristic = nullptr;
static NimBLECharacteristic* gestureCapabilitiesCharacteristic = nullptr;
static Preferences gesturePreferences;
static bool gestureDebugEnabled = false;
static String serialCommandLine;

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
    saveTrackpadConfiguration();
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

  if (rule.fingers < 1 || rule.fingers > MAX_FINGERS ||
      type < static_cast<uint8_t>(GestureType::Swipe) ||
      type > static_cast<uint8_t>(GestureType::PinchOut) ||
      action > static_cast<uint8_t>(GestureAction::DoubleClick)) {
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

  if (rule.action == GestureAction::LeftClick ||
      rule.action == GestureAction::RightClick ||
      rule.action == GestureAction::DoubleClick) {
    return rule.modifiers == 0 && rule.keyCode == 0 &&
           rule.parameter == 0;
  }

  return rule.modifiers == 0 && rule.keyCode == 0 &&
         rule.parameter == 0;
}

static bool decodeGestureConfiguration(
    const std::string& value,
    GestureConfiguration& config,
    bool migrateLegacy = false) {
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
  candidate.ruleCount = 0;

  if (candidate.swipeThreshold < 20 || candidate.swipeThreshold > 180 ||
      candidate.pinchThreshold < 8 || candidate.pinchThreshold > 120 ||
      candidate.holdDurationMs < 200 ||
      candidate.holdDurationMs > 2000 ||
      candidate.doubleTapWindowMs < 200 ||
      candidate.doubleTapWindowMs > 700) {
    return false;
  }

  size_t offset = GESTURE_CONFIG_HEADER_SIZE;
  for (uint8_t i = 0; i < ruleCount; i++) {
    GestureRule rule = {};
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

    if (migrateLegacy && rule.fingers > MAX_FINGERS && rule.fingers <= 5) continue;
    if (!isValidGestureRule(rule)) return false;
    for (uint8_t previous = 0; previous < candidate.ruleCount; previous++) {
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
    candidate.rules[candidate.ruleCount++] = rule;
  }

  config = candidate;
  return true;
}

static void initializeDefaultGestureConfig() {
  activeGestureConfig = {};
  activeGestureConfig.flags = GESTURE_FLAGS_ALL;
  activeGestureConfig.swipeThreshold = 70;
  activeGestureConfig.pinchThreshold = 28;
  activeGestureConfig.holdDurationMs = 600;
  activeGestureConfig.doubleTapWindowMs = DOUBLE_TAP_MS;
  GestureRule& oneFingerTap =
      activeGestureConfig.rules[activeGestureConfig.ruleCount++];
  oneFingerTap = {
    1,
    GestureType::Tap,
    GestureDirection::None,
    GestureAction::LeftClick,
    0,
    0,
    0
  };
  GestureRule& twoFingerTap =
      activeGestureConfig.rules[activeGestureConfig.ruleCount++];
  twoFingerTap = {
    2,
    GestureType::Tap,
    GestureDirection::None,
    GestureAction::RightClick,
    0,
    0,
    0
  };
  GestureRule& twoFingerPinchIn =
      activeGestureConfig.rules[activeGestureConfig.ruleCount++];
  twoFingerPinchIn = {
    2,
    GestureType::PinchIn,
    GestureDirection::None,
    GestureAction::KeyboardShortcut,
    0x01,
    0x2D,
    0
  };
  GestureRule& twoFingerPinchOut =
      activeGestureConfig.rules[activeGestureConfig.ruleCount++];
  twoFingerPinchOut = {
    2,
    GestureType::PinchOut,
    GestureDirection::None,
    GestureAction::KeyboardShortcut,
    0x01,
    0x2E,
    0
  };
}

static bool encodeGestureConfiguration(
    const GestureConfiguration& config,
    std::string& value) {
  if (config.ruleCount > MAX_GESTURE_RULES) return false;

  const size_t length =
      GESTURE_CONFIG_HEADER_SIZE +
      config.ruleCount * GESTURE_CONFIG_RULE_SIZE +
      GESTURE_CONFIG_CRC_SIZE;
  value.assign(length, 0);
  uint8_t* bytes = reinterpret_cast<uint8_t*>(&value[0]);
  bytes[0] = 'W';
  bytes[1] = 'T';
  bytes[2] = GESTURE_CONFIG_VERSION;
  bytes[3] = config.flags;
  bytes[4] = config.swipeThreshold;
  bytes[5] = config.pinchThreshold;
  bytes[6] = static_cast<uint8_t>(config.holdDurationMs & 0xFF);
  bytes[7] = static_cast<uint8_t>(config.holdDurationMs >> 8);
  bytes[8] = static_cast<uint8_t>(config.doubleTapWindowMs & 0xFF);
  bytes[9] = static_cast<uint8_t>(config.doubleTapWindowMs >> 8);
  bytes[10] = config.ruleCount;

  size_t offset = GESTURE_CONFIG_HEADER_SIZE;
  for (uint8_t i = 0; i < config.ruleCount; i++) {
    const GestureRule& rule = config.rules[i];
    bytes[offset] = rule.fingers;
    bytes[offset + 1] = static_cast<uint8_t>(rule.type);
    bytes[offset + 2] = static_cast<uint8_t>(rule.direction);
    bytes[offset + 3] = static_cast<uint8_t>(rule.action);
    bytes[offset + 4] = rule.modifiers;
    bytes[offset + 5] = rule.keyCode;
    bytes[offset + 6] = static_cast<uint8_t>(rule.parameter & 0xFF);
    bytes[offset + 7] = static_cast<uint8_t>(rule.parameter >> 8);
    offset += GESTURE_CONFIG_RULE_SIZE;
  }

  const uint16_t crc = gestureCrc16(bytes, length - 2);
  bytes[length - 2] = static_cast<uint8_t>(crc & 0xFF);
  bytes[length - 1] = static_cast<uint8_t>(crc >> 8);
  return true;
}

static bool saveTrackpadConfiguration() {
  GestureConfiguration config = snapshotGestureConfig();
  std::string encoded;
  if (!encodeGestureConfiguration(config, encoded)) return false;

  gesturePreferences.begin("trackpad", false);
  const size_t written =
      gesturePreferences.putBytes("gestures", encoded.data(), encoded.size());
  const size_t sensitivityWritten =
      gesturePreferences.putFloat("sensitivity", SENSITIVITY);
  gesturePreferences.end();

  if (written != encoded.size() || sensitivityWritten == 0) {
    Serial.println("[SETTINGS] Failed to save trackpad configuration");
    return false;
  }
  Serial.println("[SETTINGS] Trackpad configuration saved");
  return true;
}

static bool loadTrackpadConfiguration() {
  initializeDefaultGestureConfig();

  gesturePreferences.begin("trackpad", true);
  if (gesturePreferences.isKey("sensitivity")) {
    const float sensitivity = gesturePreferences.getFloat("sensitivity");
    if (isfinite(sensitivity) &&
        sensitivity >= 0.5f &&
        sensitivity <= 3.0f) {
      SENSITIVITY = sensitivity;
    }
  }

  const size_t encodedSize =
      gesturePreferences.getBytesLength("gestures");
  if (encodedSize > 0 && encodedSize <= 11 + 32 * 8 + 2) {
    std::vector<uint8_t> encoded(encodedSize);
    if (gesturePreferences.getBytes(
            "gestures", encoded.data(), encodedSize) == encodedSize) {
      GestureConfiguration loaded;
      if (decodeGestureConfiguration(
              std::string(
                  reinterpret_cast<const char*>(encoded.data()),
                  encodedSize),
              loaded, true)) {
        portENTER_CRITICAL(&gestureConfigMux);
        activeGestureConfig = loaded;
        portEXIT_CRITICAL(&gestureConfigMux);
        gesturePreferences.end();
        if (encoded[10] != loaded.ruleCount) saveTrackpadConfiguration();
        Serial.printf(
            "[SETTINGS] Loaded %u saved gesture mappings\n",
            static_cast<unsigned>(loaded.ruleCount)
        );
        return true;
      }
    }
  }
  gesturePreferences.end();
  Serial.println("[SETTINGS] No valid saved configuration; defaults loaded");
  return false;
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
      saveTrackpadConfiguration();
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

class GestureReadbackCallback : public NimBLECharacteristicCallbacks {
public:
  void onRead(NimBLECharacteristic* characteristic,
              NimBLEConnInfo& connInfo) override {
    (void)connInfo;
    std::string encoded;
    if (encodeGestureConfiguration(snapshotGestureConfig(), encoded)) {
      characteristic->setValue(encoded);
    } else {
      characteristic->setValue(std::string());
    }
  }
};

static GestureReadbackCallback gestureReadbackCallback;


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

// Approximate single-cell LiPo discharge curve; calibrate against actual pack.
static int estimateBatteryPercent(uint32_t mv) {
  static constexpr uint16_t volts[] = {3300, 3500, 3650, 3700, 3750, 3800, 3900, 4000, 4100, 4200};
  static constexpr uint8_t levels[] = {0, 5, 10, 20, 30, 45, 60, 75, 90, 100};
  if (mv <= volts[0]) return 0;
  for (size_t i = 1; i < sizeof(levels); ++i) {
    if (mv <= volts[i]) {
      const uint32_t span = volts[i] - volts[i - 1];
      return levels[i - 1] + ((mv - volts[i - 1]) *
          (levels[i] - levels[i - 1]) + span / 2) / span;
    }
  }
  return 100;
}

// Equal resistors halve cell voltage. Trim extremes and smooth valid readings.
static void updateBattery(uint32_t now, bool force) {
  if (!force && now - lastBatteryMs < BATTERY_INTERVAL_MS) return;
  lastBatteryMs = now;
  analogReadMilliVolts(PIN_BATTERY); // discard first conversion
  uint32_t sum = 0, lo = UINT32_MAX, hi = 0;
  for (int i = 0; i < 16; ++i) {
    const uint32_t sample = analogReadMilliVolts(PIN_BATTERY);
    sum += sample;
    if (sample < lo) lo = sample;
    if (sample > hi) hi = sample;
  }
  const uint32_t mv = ((sum - lo - hi) * 2 + 7) / 14;
  int percent = -1;
  if (mv >= 2500 && mv <= 4400) {
    filteredBatteryMv = filteredBatteryMv == 0 ? mv :
        (filteredBatteryMv * 2 + mv + 1) / 3;
    percent = estimateBatteryPercent(filteredBatteryMv);
  } else {
    filteredBatteryMv = 0;
  }
  if (percent != batteryPercent) {
    batteryPercent = percent;
    // Standard BLE Battery Level has no unavailable sentinel.
    if (percent >= 0) mouse.setBatteryLevel(static_cast<uint8_t>(percent));
  }
}

static void drawHeader(int n, int x, int y) {
  tft.fillRect(0, 0, tft.width(), 32, TFT_NAVY);
  tft.setTextSize(2);

  bool anyBtn = btnLeft.stable || btnRight.stable;
  tft.setTextColor(anyBtn ? TFT_YELLOW : TFT_WHITE, TFT_NAVY);
  tft.setCursor(10, 8);

  char status[64];
  if (n > 0) {
    snprintf(status, sizeof(status), "%s X:%-3d Y:%-3d", modeText, x, y);
  } else if (!mouse.isPaired()) {
    snprintf(status, sizeof(status), "BT Mouse | Waiting");
  } else if (btnLeft.stable && btnRight.stable) {
    snprintf(status, sizeof(status), "BT Mouse | L+R Click");
  } else if (btnLeft.stable) {
    snprintf(status, sizeof(status), "BT Mouse | L-Click");
  } else if (btnRight.stable) {
    snprintf(status, sizeof(status), "BT Mouse | R-Click");
  } else {
    snprintf(status, sizeof(status), "BT Mouse | Ready");
  }

  char battery[12];
  if (batteryPercent < 0) {
    snprintf(battery, sizeof(battery), "B:--");
  } else {
    snprintf(battery, sizeof(battery), batteryPercent <= BATTERY_CRITICAL_PERCENT ? "B:%d%%!!" :
        batteryPercent <= BATTERY_LOW_PERCENT ? "B:%d%%!" : "B:%d%%", batteryPercent);
  }
  const int batteryX = tft.width() - tft.textWidth(battery) - 8;
  if (10 + tft.textWidth(status) + 6 > batteryX) {
    tft.setTextSize(1);
    tft.setCursor(10, 12);
  }
  tft.print(status);
  tft.setTextSize(2);
  tft.setTextColor(batteryPercent < 0 ? TFT_WHITE :
      batteryPercent <= BATTERY_CRITICAL_PERCENT ? TFT_RED :
      batteryPercent <= BATTERY_LOW_PERCENT ? TFT_YELLOW : TFT_WHITE, TFT_NAVY);
  tft.setCursor(batteryX, 8);
  tft.print(battery);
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

static void syncMouseButtons() {
  if (!mouse.isPaired()) return;
  mouse.setButton(MouseButton::Left, btnLeft.stable || dragging);
  mouse.setButton(MouseButton::Right, btnRight.stable);
}

static void leftClick() {
  if (!mouse.isPaired() || btnLeft.stable || dragging) return;

  mouse.setButton(MouseButton::Left, true);
  delay(20);
  mouse.setButton(MouseButton::Left, false);
}

static void rightClick() {
  if (!mouse.isPaired() || btnRight.stable) return;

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

    syncMouseButtons();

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

static bool executeGestureAction(const GestureRule& rule) {
  switch (rule.action) {
    case GestureAction::KeyboardShortcut:
      if (!mouse.sendKeyboardShortcut(rule.modifiers, rule.keyCode)) {
        Serial.println("[GESTURE] Keyboard action could not be sent");
        return false;
      }
      return true;
    case GestureAction::ConsumerControl:
      if (!mouse.sendConsumerControl(rule.parameter)) {
        Serial.println("[GESTURE] Media action could not be sent");
        return false;
      }
      return true;
    case GestureAction::ToggleScrolling: {
      const GestureConfiguration config = snapshotGestureConfig();
      setGestureFlag(
          ScrollingEnabled,
          (config.flags & ScrollingEnabled) == 0
      );
      saveTrackpadConfiguration();
      return true;
    }
    case GestureAction::SensitivityUp:
      SENSITIVITY = fminf(3.0f, SENSITIVITY + 0.1f);
      writeSensitivityValue();
      saveTrackpadConfiguration();
      return true;
    case GestureAction::SensitivityDown:
      SENSITIVITY = fmaxf(0.5f, SENSITIVITY - 0.1f);
      writeSensitivityValue();
      saveTrackpadConfiguration();
      return true;
    case GestureAction::ToggleGestures: {
      const GestureConfiguration config = snapshotGestureConfig();
      setGestureFlag(
          GestureEnabled,
          (config.flags & GestureEnabled) == 0
      );
      saveTrackpadConfiguration();
      return true;
    }
    case GestureAction::ToggleNaturalScrolling: {
      const GestureConfiguration config = snapshotGestureConfig();
      setGestureFlag(
          NaturalScrolling,
          (config.flags & NaturalScrolling) == 0
      );
      saveTrackpadConfiguration();
      return true;
    }
    case GestureAction::ToggleTapToClick: {
      const GestureConfiguration config = snapshotGestureConfig();
      setGestureFlag(
          TapToClickEnabled,
          (config.flags & TapToClickEnabled) == 0
      );
      saveTrackpadConfiguration();
      return true;
    }
    case GestureAction::SetSensitivity:
      SENSITIVITY = static_cast<float>(rule.parameter) / 1000.0f;
      writeSensitivityValue();
      saveTrackpadConfiguration();
      return true;
    case GestureAction::LeftClick:
      leftClick();
      return true;
    case GestureAction::RightClick:
      rightClick();
      return true;
    case GestureAction::DoubleClick:
      leftClick();
      leftClick();
      return true;
    case GestureAction::Disabled:
      return false;
  }
  return false;
}

static bool dispatchGesture(
    const GestureConfiguration& config,
    uint8_t fingers,
    GestureType type,
    GestureDirection direction,
    uint32_t now) {
  const GestureRule* rule =
      findGestureRule(config, fingers, type, direction);
  if (!rule) {
    if (gestureDebugEnabled) {
      Serial.printf(
          "[GESTURE DEBUG] Rejected: fingers=%u type=%u direction=%u "
          "(no mapping)\n",
          fingers,
          static_cast<unsigned>(type),
          static_cast<unsigned>(direction)
      );
    }
    return false;
  }

  if (type == GestureType::Release ||
      lastGestureMs == 0 ||
      now - lastGestureMs >= 500) {
    const bool sent = executeGestureAction(*rule);
    lastGestureMs = now;
    if (gestureDebugEnabled) {
      Serial.printf(
          "[GESTURE DEBUG] Recognized: fingers=%u type=%u direction=%u "
          "action=%u result=%s\n",
          fingers,
          static_cast<unsigned>(type),
          static_cast<unsigned>(direction),
          static_cast<unsigned>(rule->action),
          sent ? "sent" : "not-sent"
      );
    }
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

static void resolvePendingSingleTap(
    uint32_t now,
    const GestureConfiguration& config) {
  if (!pendingSingleTap) return;
  if (now - pendingSingleTapMs <= config.doubleTapWindowMs) return;
  pendingSingleTap = false;
  if (!dispatchGesture(
          config, 1, GestureType::Tap,
          GestureDirection::None, now) &&
      (config.flags & TapToClickEnabled) != 0) {
    leftClick();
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
    dragging = false;
    syncMouseButtons();
    lastTapMs = 0;
    return;
  }

  if (isSingleTap) {
    if (pendingSingleTap &&
        now - pendingSingleTapMs <= config.doubleTapWindowMs) {
      pendingSingleTap = false;
      if (!dispatchGesture(
              config, 1, GestureType::DoubleTap,
              GestureDirection::None, now) &&
          (config.flags & TapToClickEnabled) != 0) {
        leftClick();
        leftClick();
      }
      lastTapMs = now;
      return;
    }

    const bool hasDoubleTap =
        findGestureRule(
            config, 1, GestureType::DoubleTap
        ) != nullptr;
    if (hasDoubleTap) {
      pendingSingleTap = true;
      pendingSingleTapMs = now;
      lastTapMs = 0;
      return;
    }

    if (!dispatchGesture(
            config, 1, GestureType::Tap,
            GestureDirection::None, now) &&
        (config.flags & TapToClickEnabled) != 0) {
      leftClick();
    }
    lastTapMs = now;
  } else {
    pendingSingleTap = false;
    lastTapMs = 0;
  }
}

// --------------------------- Serial configuration ------------------------

static uint8_t splitSerialCommand(
    String command,
    String parts[],
    uint8_t maximumParts) {
  command.trim();
  uint8_t count = 0;
  int start = 0;
  while (count < maximumParts) {
    while (start < (int)command.length() &&
           command[start] == ' ') {
      start++;
    }
    if (start >= (int)command.length()) break;
    int end = command.indexOf(' ', start);
    if (end < 0) end = command.length();
    parts[count++] = command.substring(start, end);
    start = end + 1;
  }
  for (uint8_t i = 0; i < count; i++) {
    parts[i].trim();
    parts[i].toUpperCase();
  }
  return count;
}

static GestureDirection gestureDirectionFromName(
    const String& name) {
  if (name == "SWIPE_UP" || name == "UP") return GestureDirection::Up;
  if (name == "SWIPE_DOWN" || name == "DOWN") return GestureDirection::Down;
  if (name == "SWIPE_LEFT" || name == "LEFT") return GestureDirection::Left;
  if (name == "SWIPE_RIGHT" || name == "RIGHT") return GestureDirection::Right;
  return GestureDirection::None;
}

static GestureType gestureTypeFromName(
    const String& name) {
  if (name == "SWIPE_UP" || name == "SWIPE_DOWN" ||
      name == "SWIPE_LEFT" || name == "SWIPE_RIGHT") {
    return GestureType::Swipe;
  }
  if (name == "TAP") return GestureType::Tap;
  if (name == "DOUBLE_TAP") return GestureType::DoubleTap;
  if (name == "LONG_PRESS") return GestureType::LongPress;
  if (name == "HOLD") return GestureType::Hold;
  if (name == "RELEASE") return GestureType::Release;
  if (name == "PINCH_IN") return GestureType::PinchIn;
  if (name == "PINCH_OUT" || name == "SPREAD") {
    return GestureType::PinchOut;
  }
  return static_cast<GestureType>(0);
}

static bool parseSerialAction(
    const String& name,
    GestureRule& rule) {
  rule.modifiers = 0;
  rule.keyCode = 0;
  rule.parameter = 0;

  if (name == "DISABLED" || name == "NONE") {
    rule.action = GestureAction::Disabled;
  } else if (name == "SHOW_DESKTOP") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x08;
    rule.keyCode = 0x07;
  } else if (name == "TASK_VIEW") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x08;
    rule.keyCode = 0x2B;
  } else if (name == "PREV_DESKTOP") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x09;
    rule.keyCode = 0x50;
  } else if (name == "NEXT_DESKTOP") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x09;
    rule.keyCode = 0x4F;
  } else if (name == "SWITCH_APPS") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x04;
    rule.keyCode = 0x2B;
  } else if (name == "START_MENU") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x08;
  } else if (name == "SETTINGS") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x08;
    rule.keyCode = 0x0C;
  } else if (name == "FILE_EXPLORER") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x08;
    rule.keyCode = 0x08;
  } else if (name == "LOCK_WINDOWS") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x08;
    rule.keyCode = 0x0F;
  } else if (name == "SCREENSHOT") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.keyCode = 0x46;
  } else if (name == "SCREEN_SNIPPING") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x0A;
    rule.keyCode = 0x16;
  } else if (name == "COPY") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x01;
    rule.keyCode = 0x06;
  } else if (name == "PASTE") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x01;
    rule.keyCode = 0x19;
  } else if (name == "CUT") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x01;
    rule.keyCode = 0x1B;
  } else if (name == "UNDO") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x01;
    rule.keyCode = 0x1D;
  } else if (name == "REDO") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x01;
    rule.keyCode = 0x1C;
  } else if (name == "SELECT_ALL") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x01;
    rule.keyCode = 0x04;
  } else if (name == "MINIMIZE_WINDOW") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x08;
    rule.keyCode = 0x51;
  } else if (name == "MAXIMIZE_WINDOW") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x08;
    rule.keyCode = 0x52;
  } else if (name == "CLOSE_WINDOW") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x04;
    rule.keyCode = 0x3D;
  } else if (name == "PREV_TAB") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x03;
    rule.keyCode = 0x2B;
  } else if (name == "NEXT_TAB") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x01;
    rule.keyCode = 0x2B;
  } else if (name == "ZOOM_IN") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x01;
    rule.keyCode = 0x2E;
  } else if (name == "ZOOM_OUT") {
    rule.action = GestureAction::KeyboardShortcut;
    rule.modifiers = 0x01;
    rule.keyCode = 0x2D;
  } else if (name == "PLAY_PAUSE") {
    rule.action = GestureAction::ConsumerControl;
    rule.parameter = 0x00CD;
  } else if (name == "NEXT_TRACK" || name == "NEXT_TRACKS") {
    rule.action = GestureAction::ConsumerControl;
    rule.parameter = 0x00B5;
  } else if (name == "PREV_TRACK" || name == "PREVIOUS_TRACK") {
    rule.action = GestureAction::ConsumerControl;
    rule.parameter = 0x00B6;
  } else if (name == "VOLUME_UP") {
    rule.action = GestureAction::ConsumerControl;
    rule.parameter = 0x00E9;
  } else if (name == "VOLUME_DOWN") {
    rule.action = GestureAction::ConsumerControl;
    rule.parameter = 0x00EA;
  } else if (name == "MUTE") {
    rule.action = GestureAction::ConsumerControl;
    rule.parameter = 0x00E2;
  } else if (name == "TOGGLE_SCROLLING") {
    rule.action = GestureAction::ToggleScrolling;
  } else if (name == "SENSITIVITY_UP") {
    rule.action = GestureAction::SensitivityUp;
  } else if (name == "SENSITIVITY_DOWN") {
    rule.action = GestureAction::SensitivityDown;
  } else if (name == "TOGGLE_GESTURES") {
    rule.action = GestureAction::ToggleGestures;
  } else if (name == "TOGGLE_NATURAL_SCROLLING") {
    rule.action = GestureAction::ToggleNaturalScrolling;
  } else if (name == "TOGGLE_TAP_TO_CLICK") {
    rule.action = GestureAction::ToggleTapToClick;
  } else if (name == "LEFT_CLICK") {
    rule.action = GestureAction::LeftClick;
  } else if (name == "RIGHT_CLICK") {
    rule.action = GestureAction::RightClick;
  } else if (name == "DOUBLE_CLICK") {
    rule.action = GestureAction::DoubleClick;
  } else {
    return false;
  }
  return true;
}

static bool installSerialGestureMapping(
    uint8_t fingers,
    GestureType type,
    GestureDirection direction,
    const GestureRule& replacement) {
  if (fingers < 1 || fingers > MAX_FINGERS ||
      type == static_cast<GestureType>(0)) {
    return false;
  }

  GestureConfiguration config = snapshotGestureConfig();
  for (uint8_t i = 0; i < config.ruleCount; i++) {
    GestureRule& existing = config.rules[i];
    if (existing.fingers == fingers &&
        existing.type == type &&
        existing.direction == direction) {
      existing = replacement;
      if (!isValidGestureRule(existing)) return false;
      portENTER_CRITICAL(&gestureConfigMux);
      activeGestureConfig = config;
      gestureConfigGeneration++;
      gestureCapabilitiesDirty = true;
      gestureConfigChanged = true;
      portEXIT_CRITICAL(&gestureConfigMux);
      return true;
    }
  }

  if (config.ruleCount >= MAX_GESTURE_RULES) return false;
  GestureRule& newRule = config.rules[config.ruleCount++];
  newRule = replacement;
  if (!isValidGestureRule(newRule)) return false;
  portENTER_CRITICAL(&gestureConfigMux);
  activeGestureConfig = config;
  gestureConfigGeneration++;
  gestureCapabilitiesDirty = true;
  gestureConfigChanged = true;
  portEXIT_CRITICAL(&gestureConfigMux);
  return true;
}

static void printGestureActions() {
  Serial.println(
      "Actions: SHOW_DESKTOP TASK_VIEW PREV_DESKTOP NEXT_DESKTOP "
      "SWITCH_APPS START_MENU SETTINGS FILE_EXPLORER LOCK_WINDOWS "
      "SCREENSHOT SCREEN_SNIPPING COPY PASTE CUT UNDO REDO SELECT_ALL "
      "MINIMIZE_WINDOW MAXIMIZE_WINDOW CLOSE_WINDOW PREV_TAB NEXT_TAB "
      "ZOOM_IN ZOOM_OUT PLAY_PAUSE NEXT_TRACK PREV_TRACK VOLUME_UP "
      "VOLUME_DOWN MUTE TOGGLE_SCROLLING SENSITIVITY_UP "
      "SENSITIVITY_DOWN TOGGLE_GESTURES TOGGLE_NATURAL_SCROLLING "
      "TOGGLE_TAP_TO_CLICK LEFT_CLICK RIGHT_CLICK DOUBLE_CLICK DISABLED"
  );
}

static void printGestureTypes() {
  Serial.println(
      "Types: SWIPE_UP SWIPE_DOWN SWIPE_LEFT SWIPE_RIGHT TAP "
      "DOUBLE_TAP LONG_PRESS HOLD RELEASE PINCH_IN PINCH_OUT"
  );
}

static void printGestureList() {
  GestureConfiguration config = snapshotGestureConfig();
  Serial.printf("Gesture mappings: %u\n", config.ruleCount);
  for (uint8_t i = 0; i < config.ruleCount; i++) {
    const GestureRule& rule = config.rules[i];
    Serial.printf(
        "  %u fingers type=%u direction=%u action=%u "
        "modifiers=0x%02X key=0x%02X parameter=%u\n",
        rule.fingers,
        static_cast<unsigned>(rule.type),
        static_cast<unsigned>(rule.direction),
        static_cast<unsigned>(rule.action),
        rule.modifiers,
        rule.keyCode,
        rule.parameter
    );
  }
}

static void printSettings() {
  GestureConfiguration config = snapshotGestureConfig();
  Serial.printf(
      "Sensitivity=%.2f scrolling=%s natural=%s tapToClick=%s "
      "gestures=%s swipeThreshold=%u pinchThreshold=%u holdMs=%u "
      "doubleTapMs=%u\n",
      SENSITIVITY,
      (config.flags & ScrollingEnabled) ? "on" : "off",
      (config.flags & NaturalScrolling) ? "on" : "off",
      (config.flags & TapToClickEnabled) ? "on" : "off",
      (config.flags & GestureEnabled) ? "on" : "off",
      config.swipeThreshold,
      config.pinchThreshold,
      config.holdDurationMs,
      config.doubleTapWindowMs
  );
}

static void printStatus() {
  NimBLEServer* server = mouse.getServer();
  uint8_t maximumObserved = 0;
  for (uint8_t fingers = 1; fingers <= MAX_FINGERS; fingers++) {
    if (observedFingerMask & (1 << (fingers - 1))) {
      maximumObserved = fingers;
    }
  }
  Serial.printf(
      "STATUS firmware=running HID=%s peer=%s activePeers=%u "
      "maxObserved=%u debug=%s\n",
      mouse.isConnected() ? "connected" : "disconnected",
      mouse.isPaired() ? "identified" : "none",
      server ? static_cast<unsigned>(server->getConnectedCount()) : 0,
      maximumObserved,
      gestureDebugEnabled ? "on" : "off"
  );
}

static bool setSerialSetting(
    String setting,
    String value) {
  GestureConfiguration config = snapshotGestureConfig();
  setting.toUpperCase();
  value.toUpperCase();

  if (setting == "SENSITIVITY") {
    const float sensitivity = value.toFloat();
    if (sensitivity < 0.5f || sensitivity > 3.0f) return false;
    SENSITIVITY = sensitivity;
  } else if (setting == "SCROLLING") {
    if (value != "ON" && value != "OFF") return false;
    setGestureFlag(ScrollingEnabled, value == "ON");
  } else if (setting == "NATURAL_SCROLLING") {
    if (value != "ON" && value != "OFF") return false;
    setGestureFlag(NaturalScrolling, value == "ON");
  } else if (setting == "TAP_TO_CLICK") {
    if (value != "ON" && value != "OFF") return false;
    setGestureFlag(TapToClickEnabled, value == "ON");
  } else if (setting == "GESTURES") {
    if (value != "ON" && value != "OFF") return false;
    setGestureFlag(GestureEnabled, value == "ON");
  } else if (setting == "SWIPE_THRESHOLD") {
    const uint16_t threshold = value.toInt();
    if (threshold < 20 || threshold > 180) return false;
    portENTER_CRITICAL(&gestureConfigMux);
    activeGestureConfig.swipeThreshold = static_cast<uint8_t>(threshold);
    gestureConfigGeneration++;
    gestureCapabilitiesDirty = true;
    portEXIT_CRITICAL(&gestureConfigMux);
  } else if (setting == "PINCH_THRESHOLD") {
    const uint16_t threshold = value.toInt();
    if (threshold < 8 || threshold > 120) return false;
    portENTER_CRITICAL(&gestureConfigMux);
    activeGestureConfig.pinchThreshold = static_cast<uint8_t>(threshold);
    gestureConfigGeneration++;
    gestureCapabilitiesDirty = true;
    portEXIT_CRITICAL(&gestureConfigMux);
  } else if (setting == "HOLD_MS") {
    const uint16_t duration = value.toInt();
    if (duration < 200 || duration > 2000) return false;
    portENTER_CRITICAL(&gestureConfigMux);
    activeGestureConfig.holdDurationMs = duration;
    gestureConfigGeneration++;
    gestureCapabilitiesDirty = true;
    portEXIT_CRITICAL(&gestureConfigMux);
  } else if (setting == "DOUBLE_TAP_MS") {
    const uint16_t duration = value.toInt();
    if (duration < 200 || duration > 700) return false;
    portENTER_CRITICAL(&gestureConfigMux);
    activeGestureConfig.doubleTapWindowMs = duration;
    gestureConfigGeneration++;
    gestureCapabilitiesDirty = true;
    portEXIT_CRITICAL(&gestureConfigMux);
  } else {
    return false;
  }
  return true;
}

static void processSerialCommandLine(String command) {
  command.trim();
  if (command.length() == 0) return;

  String parts[12];
  const uint8_t count = splitSerialCommand(command, parts, 12);
  if (count == 0) return;

  if (count == 1 && parts[0] == "HELP") {
    Serial.println("Commands:");
    Serial.println("HELP");
    Serial.println("STATUS");
    Serial.println("GESTURE LIST|ACTIONS|TYPES|CAPS");
    Serial.println("GESTURE SET <fingers> <gesture> <action>");
    Serial.println("GESTURE CUSTOM <fingers> <gesture> <key>");
    Serial.println("GESTURE ENABLE|DISABLE <fingers> <gesture>");
    Serial.println("GESTURE TEST <action>");
    Serial.println("GESTURE DEBUG ON|OFF");
    Serial.println("GESTURE SAVE|LOAD|RESET");
    Serial.println("SETTINGS LIST");
    Serial.println("SETTINGS SET <name> <value>");
    Serial.println("SETTINGS SAVE|RESET");
  } else if (count == 1 && parts[0] == "STATUS") {
    printStatus();
  } else if (parts[0] == "GESTURE" && count >= 2) {
    if (parts[1] == "LIST") printGestureList();
    else if (parts[1] == "ACTIONS") printGestureActions();
    else if (parts[1] == "TYPES") printGestureTypes();
    else if (parts[1] == "CAPS") {
      uint8_t maximumObserved = 0;
      for (uint8_t fingers = 1; fingers <= MAX_FINGERS; fingers++) {
        if (observedFingerMask & (1 << (fingers - 1))) {
          maximumObserved = fingers;
        }
      }
      Serial.printf(
          "Gesture capabilities: driverMaxPoints=%u observedMask=0x%02X "
          "maxObserved=%u\n",
          GESTURE_DRIVER_MAX_POINTS,
          observedFingerMask,
          maximumObserved
      );
    } else if (parts[1] == "DEBUG" && count >= 3) {
      gestureDebugEnabled = parts[2] == "ON";
      Serial.printf(
          "[GESTURE] Debug %s\n",
          gestureDebugEnabled ? "enabled" : "disabled"
      );
    } else if (parts[1] == "SAVE") {
      saveTrackpadConfiguration();
    } else if (parts[1] == "LOAD") {
      loadTrackpadConfiguration();
      gestureConfigChanged = true;
    } else if (parts[1] == "RESET") {
      initializeDefaultGestureConfig();
      gestureConfigGeneration++;
      gestureConfigChanged = true;
      gestureCapabilitiesDirty = true;
      saveTrackpadConfiguration();
    } else if (parts[1] == "TEST" && count >= 3) {
      GestureRule rule = {};
      String actionName = "";
      for (uint8_t i = 2; i < count; i++) {
        if (i > 2) actionName += "_";
        actionName += parts[i];
      }
      if (parseSerialAction(actionName, rule)) {
        const bool result = executeGestureAction(rule);
        Serial.printf(
            "[GESTURE TEST] action=%s result=%s\n",
            actionName.c_str(),
            result ? "sent" : "not-sent"
        );
      } else {
        Serial.println("[GESTURE TEST] Unknown action");
      }
    } else if ((parts[1] == "SET" || parts[1] == "ENABLE" ||
                parts[1] == "DISABLE") &&
               count >= 4) {
      const uint8_t fingers = parts[2].toInt();
      const GestureType type = gestureTypeFromName(parts[3]);
      GestureDirection direction =
          gestureDirectionFromName(parts[3]);
      if (fingers < 1 || fingers > MAX_FINGERS ||
          type == static_cast<GestureType>(0)) {
        Serial.println("[GESTURE] Invalid fingers or gesture type");
        return;
      }

      GestureRule rule = {};
      rule.fingers = fingers;
      rule.type = type;
      rule.direction = direction;

      if (parts[1] == "DISABLE") {
        rule.action = GestureAction::Disabled;
      } else if (parts[1] == "ENABLE") {
        rule.action = GestureAction::KeyboardShortcut;
        if (count < 5) {
          Serial.println("[GESTURE] ENABLE requires an action");
          return;
        }
        String actionName = "";
        for (uint8_t i = 4; i < count; i++) {
          if (i > 4) actionName += "_";
          actionName += parts[i];
        }
        if (!parseSerialAction(actionName, rule)) {
          Serial.println("[GESTURE] Unknown action");
          return;
        }
      } else {
        if (count < 5) {
          Serial.println("[GESTURE] SET requires an action");
          return;
        }
        String actionName = "";
        for (uint8_t i = 4; i < count; i++) {
          if (i > 4) actionName += "_";
          actionName += parts[i];
        }
        if (!parseSerialAction(actionName, rule)) {
          Serial.println("[GESTURE] Unknown action");
          return;
        }
      }

      if (installSerialGestureMapping(
              fingers, type, direction, rule)) {
        saveTrackpadConfiguration();
        Serial.println("[GESTURE] Mapping updated");
      } else {
        Serial.println("[GESTURE] Invalid or conflicting mapping");
      }
    } else if (parts[1] == "CUSTOM" && count >= 5) {
      const uint8_t fingers = parts[2].toInt();
      const GestureType type = gestureTypeFromName(parts[3]);
      GestureDirection direction =
          gestureDirectionFromName(parts[3]);
      GestureRule rule = {};
      rule.fingers = fingers;
      rule.type = type;
      rule.direction = direction;
      rule.action = GestureAction::KeyboardShortcut;

      rule.modifiers = 0;
      rule.keyCode = 0;
      for (uint8_t i = 4; i < count - 1; i++) {
        if (parts[i] == "CTRL") rule.modifiers |= 0x01;
        else if (parts[i] == "SHIFT") rule.modifiers |= 0x02;
        else if (parts[i] == "ALT") rule.modifiers |= 0x04;
        else if (parts[i] == "WIN" || parts[i] == "WINDOWS") {
          rule.modifiers |= 0x08;
        }
      }

      const String key = parts[count - 1];
      if (key.length() == 1) {
        const char c = key.charAt(0);
        if (c >= 'A' && c <= 'Z') rule.keyCode = c - 'A' + 0x04;
        else if (c >= '0' && c <= '9') {
          rule.keyCode =
              c == '0' ? 0x27 : static_cast<uint8_t>(c - '1' + 0x1E);
        }
      } else if (key == "ENTER") rule.keyCode = 0x28;
      else if (key == "ESC") rule.keyCode = 0x29;
      else if (key == "TAB") rule.keyCode = 0x2B;
      else if (key == "SPACE") rule.keyCode = 0x2C;
      else if (key == "MINUS") rule.keyCode = 0x2D;
      else if (key == "EQUAL") rule.keyCode = 0x2E;
      else if (key.length() >= 2 && key.charAt(0) == 'F') {
        const uint8_t number = key.substring(1).toInt();
        if (number >= 1 && number <= 12) {
          rule.keyCode = static_cast<uint8_t>(0x39 + number);
        }
      }

      if (rule.keyCode == 0 && rule.modifiers == 0) {
        Serial.println("[GESTURE] Invalid custom key");
        return;
      }
      if (installSerialGestureMapping(
              fingers, type, direction, rule)) {
        saveTrackpadConfiguration();
        Serial.println("[GESTURE] Custom mapping updated");
      } else {
        Serial.println("[GESTURE] Invalid or conflicting mapping");
      }
    } else {
      Serial.println("[GESTURE] Unknown gesture command");
    }
  } else if (parts[0] == "SETTINGS") {
    if (count >= 2 && parts[1] == "LIST") printSettings();
    else if (count >= 4 && parts[1] == "SET") {
      if (setSerialSetting(parts[2], parts[3])) {
        saveTrackpadConfiguration();
        Serial.println("[SETTINGS] Value updated");
      } else {
        Serial.println("[SETTINGS] Invalid setting or value");
      }
    } else if (count >= 2 && parts[1] == "SAVE") {
      saveTrackpadConfiguration();
    } else if (count >= 2 && parts[1] == "RESET") {
      SENSITIVITY = 1.4f;
      initializeDefaultGestureConfig();
      gestureConfigGeneration++;
      gestureConfigChanged = true;
      gestureCapabilitiesDirty = true;
      saveTrackpadConfiguration();
      Serial.println("[SETTINGS] Factory defaults restored");
    } else {
      Serial.println("[SETTINGS] Unknown settings command");
    }
  } else {
    Serial.println("Unknown command. Send HELP.");
  }
}

static void processSerialCommands() {
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r') continue;
    if (c == '\n') {
      processSerialCommandLine(serialCommandLine);
      serialCommandLine = "";
    } else if (serialCommandLine.length() < 240) {
      serialCommandLine += c;
    } else {
      serialCommandLine = "";
      Serial.println("[SERIAL] Command too long");
    }
  }
}

// ------------------------------ Arduino ----------------------------------

void setup() {
  Serial.begin(115200);
  Serial.println(
      "[SERIAL] 115200 baud, newline line endings, send HELP"
  );

  // INITIALIZE DISPLAY FIRST
  tft.init();
  tft.setBrightness(255);
  tft.fillScreen(TFT_BLACK);

  // Read the initial battery level before the existing BLE startup.
  pinMode(PIN_BATTERY, INPUT);
  analogSetPinAttenuation(PIN_BATTERY, ADC_11db);
  updateBattery(millis(), true);

  // START BLUETOOTH
  mouse.setLogLevel(HIDLogLevel::Normal);
  mouse.enableKeyboard();
  mouse.enableConsumerControl();
  loadTrackpadConfiguration();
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
  NimBLECharacteristic* readbackCharacteristic =
      trackpadService ? trackpadService->getCharacteristic(
          "12345678-1234-1234-1234-1234567890B0") : nullptr;
  if (readbackCharacteristic) {
    readbackCharacteristic->setCallbacks(&gestureReadbackCallback);
    Serial.println("[GESTURE] Configuration readback ready");
  } else {
    Serial.println("[GESTURE] Configuration readback unavailable");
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
  processSerialCommands();
  uint32_t now = millis();
  logBluetoothDiagnostics(now);

  bool leftChanged = PHYSICAL_BUTTONS_ENABLED && pollButton(btnLeft, now);
  bool rightChanged = PHYSICAL_BUTTONS_ENABLED && pollButton(btnRight, now);
  bool btnChanged = leftChanged || rightChanged;
  static bool buttonsWerePaired = false;
  const bool buttonsPaired = mouse.isPaired();
  if (buttonsPaired && !buttonsWerePaired) syncMouseButtons();
  buttonsWerePaired = buttonsPaired;

  if (now - lastFrameMs < TRAIL_STEP_MS) return;

  lastFrameMs = now;
  updateBattery(now, false);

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
  resolvePendingSingleTap(now, gestureConfig);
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

  if (gestureDebugEnabled && n != prevCount) {
    Serial.printf(
        "[GESTURE DEBUG] Touch count changed: %d -> %d\n",
        prevCount,
        n
    );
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
          (now - lastTapMs) <= DOUBLE_TAP_MS &&
          findGestureRule(
              gestureConfig, 1, GestureType::DoubleTap
          ) == nullptr) {

        dragging = true;
        modeText = "Drag";

        syncMouseButtons();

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

        syncMouseButtons();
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
  static int lastBatteryPercent = -2;

  bool paired = mouse.isPaired();

  if (btnChanged ||
      n != lastN ||
      modeText != lastMode ||
      paired != lastPaired ||
      batteryPercent != lastBatteryPercent ||
      (n > 0 &&
       ((int)cx != lastHX || (int)cy != lastHY))) {

    drawHeader(n, (int)cx, (int)cy);

    lastN = n;
    lastMode = modeText;
    lastHX = (int)cx;
    lastHY = (int)cy;
    lastPaired = paired;
    lastBatteryPercent = batteryPercent;
  }

  prevCount = n;
}
