
/**
 * HijelHID_BLEMouse.h
 *
 * Header and public API for the HijelHID_BLEMouse library.
 * Built on NimBLE-Arduino 2.3.8+
 * Copyright (c) 2026 Hijel. All rights reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     https://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#pragma once

#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <stdarg.h>

// ---------------------------------------------------------------------------
// Button identifiers
// ---------------------------------------------------------------------------

enum class MouseButton : uint8_t {
    Left    = 0x01,
    Right   = 0x02,
    Middle  = 0x04,
    Back    = 0x08,
    Forward = 0x10,
};

#define MOUSE_REPORT_ID_MOUSE 0x01
#define HID_REPORT_ID_KEYBOARD 0x02
#define HID_REPORT_ID_CONSUMER 0x03

#ifndef MOUSE_MOVE_BUFFER_SIZE
#define MOUSE_MOVE_BUFFER_SIZE 128
#endif

#if MOUSE_MOVE_BUFFER_SIZE < 1
#error "MOUSE_MOVE_BUFFER_SIZE must be at least 1"
#endif

// ---------------------------------------------------------------------------
// Enumerations
// ---------------------------------------------------------------------------

enum class HIDRate : uint16_t {
    Hz25  = 32,
    Hz50  = 16,
    Hz100 = 8,
    Hz125 = 6,
};

enum class HIDSecurity {
    JustWorks,
    Passkey,
};

enum class HIDLogLevel {
    Off     = 0,
    Normal  = 1,
    Verbose = 2,
};

// ---------------------------------------------------------------------------
// HijelBLEMouse
// ---------------------------------------------------------------------------

class HijelBLEMouse {

public:

    // Constructor / lifecycle

    HijelBLEMouse(
        const char* deviceName       = "BLE Mouse",
        const char* manufacturer     = "Hijel",
        uint8_t     batteryLevel     = 100,
        uint8_t     buttonCount      = 5,
        bool        horizontalScroll = false
    );

    void begin();
    void enableKeyboard();
    void enableConsumerControl();
    NimBLECharacteristic* getSensitivityCharacteristic();
    NimBLECharacteristic* getGestureConfigurationCharacteristic();
    NimBLECharacteristic* getGestureCapabilitiesCharacteristic();

    // -----------------------------------------------------------------------
    // Custom GATT access
    // Returns the existing NimBLE server created by begin().
    // Call only after begin() has been called.
    // -----------------------------------------------------------------------

    NimBLEServer* getServer();

    // Configuration

    void setUpdateRate(HIDRate rate);
    void setTxPower(uint8_t level);
    void setBatteryLevel(uint8_t percent);
    void setSecurityMode(HIDSecurity mode);
    void setPasskeyCallback(void (*callback)(uint32_t passkey));
    void setLogLevel(HIDLogLevel level);

    // Base layer — state setters

    void move(int16_t dx, int16_t dy);
    void addScroll(int8_t dz);
    void addScrollH(int8_t dz);
    void setButton(MouseButton button, bool pressed);
    void setButtons(uint8_t mask);
    bool sendKeyboardShortcut(uint8_t modifiers, uint8_t keyCode);
    bool sendConsumerControl(uint16_t usageCode);

    // Base layer — status

    bool isConnected();
    bool isPaired();
    bool isBonded();
    void clearBonds();
    uint32_t getIdleTime();

    // Sleep helpers

    void beforeSleep();
    void afterWake();

    // Macro layer

    void moveTo(int16_t dx, int16_t dy, uint32_t durationMs = 0);
    void scroll(int16_t dz);
    void scrollH(int16_t dz);
    void press(MouseButton button);
    void release(MouseButton button);
    void releaseAll();
    void click(MouseButton button, uint16_t releaseDelay_ms = 0);
    void doubleClick(MouseButton button, uint16_t releaseDelay_ms = 0,
                     uint16_t betweenDelay_ms = 0);

private:

    enum class ConnState { Disconnected, Connecting, Active, Idle };

    // BLE objects

    NimBLEServer*         _pServer      = nullptr;
    NimBLEHIDDevice*      _pHIDDevice   = nullptr;
    NimBLECharacteristic* _pInputReport = nullptr;
    NimBLECharacteristic* _pKeyboardInputReport = nullptr;
    NimBLECharacteristic* _pConsumerInputReport = nullptr;
    NimBLECharacteristic* _pSensitivityCharacteristic = nullptr;
    NimBLECharacteristic* _pGestureConfigurationCharacteristic = nullptr;
    NimBLECharacteristic* _pGestureCapabilitiesCharacteristic = nullptr;

    // Configuration

    const char*  _deviceName;
    const char*  _manufacturer;
    uint8_t      _batteryLevel;
    uint8_t      _buttonCount;
    bool         _horizontalScroll;
    bool         _keyboardEnabled = false;
    bool         _consumerControlEnabled = false;
    HIDRate      _updateRate   = HIDRate::Hz125;
    uint8_t      _txPowerLevel = 8;
    HIDSecurity  _securityMode = HIDSecurity::JustWorks;
    HIDLogLevel  _logLevel     = HIDLogLevel::Off;

    void (*_passkeyCallback)(uint32_t passkey) = nullptr;

    // Spinlock

    portMUX_TYPE _spinlock = portMUX_INITIALIZER_UNLOCKED;

    // Input state

    struct InputState {
        uint8_t buttons = 0;
        int8_t  x       = 0;
        int8_t  y       = 0;
        int8_t  scrollV = 0;
        int8_t  scrollH = 0;
    };

    InputState _state;

    // Scroll remainder accumulators

    int32_t _remainingScroll  = 0;
    int32_t _remainingScrollH = 0;

    // moveTo() circular FIFO buffer

    struct MoveEntry {
        int8_t x;
        int8_t y;
    };

    MoveEntry _moveBuffer[MOUSE_MOVE_BUFFER_SIZE];
    volatile uint16_t _moveBufHead  = 0;
    volatile uint16_t _moveBufTail  = 0;
    volatile uint16_t _moveBufCount = 0;

    // Connection state

    struct PeerState {
        uint16_t connHandle = BLE_HS_CONN_HANDLE_NONE;
        bool encrypted = false;
        bool hidSubscribed = false;
    };

    PeerState _peers[CONFIG_BT_NIMBLE_MAX_CONNECTIONS] = {};
    volatile bool _connected = false;
    volatile bool _paired = false;
    volatile uint16_t _connHandle = BLE_HS_CONN_HANDLE_NONE;
    ConnState _connState = ConnState::Disconnected;
    volatile uint32_t _lastInputTime = 0;

    static constexpr uint32_t _idleThreshold   = 5000;
    static constexpr uint16_t _idleLatency     = 80;
    static constexpr uint16_t _idleInterval    = 6;
    static constexpr uint16_t _connectInterval = 32;
    static constexpr uint16_t _connTimeout     = 300;

    // FreeRTOS send task

    TaskHandle_t _sendTaskHandle = nullptr;
    volatile bool _stopSendTask = false;

    static void _sendTaskEntry(void* arg);
    void _sendTask();

    // Internal helpers

    void _log(HIDLogLevel level, const char* fmt, ...) const;
    void _buildReportDescriptor(uint8_t* buf, uint16_t* len);
    void _writePointerBlock(uint8_t*& p);
    void _sendReport();
    void _drainAccumulators();

    void _updateConnParams(uint16_t minInterval, uint16_t maxInterval,
                           uint16_t latency, uint16_t timeout);

    void _applyTxPower();
    uint16_t _reportIntervalMs() const;

    bool _moveBufPush(int8_t x, int8_t y);
    void _moveBufPop();

    PeerState* _findPeer(uint16_t connHandle);
    PeerState* _addPeer(uint16_t connHandle, bool encrypted);
    void _removePeer(uint16_t connHandle);
    bool _hasActivePeers() const;
    bool _getHIDConnHandle(uint16_t& connHandle);
    void _activateHIDPeer(PeerState& peer);
    void _promoteHIDPeer();
    void _ensureAdvertising();
    void _handleInputReportSubscription(
        uint16_t connHandle,
        bool encrypted,
        bool subscribed
    );

    static int8_t _txLevelToDbm(uint8_t level);
    static int8_t _clampInt8(int16_t value);
    static int8_t _clampDrain(int32_t& acc);

    // NimBLE server callbacks

    class ServerCallbacks : public NimBLEServerCallbacks {
    public:
        explicit ServerCallbacks(HijelBLEMouse* parent) : _parent(parent) {}

        void onConnect(NimBLEServer* pServer,
                       NimBLEConnInfo& connInfo) override;

        void onDisconnect(NimBLEServer* pServer,
                          NimBLEConnInfo& connInfo,
                          int reason) override;

        void onAuthenticationComplete(
            NimBLEConnInfo& connInfo) override;

        uint32_t onPassKeyDisplay() override;

        void onConfirmPassKey(
            NimBLEConnInfo& connInfo,
            uint32_t pin) override;

    private:
        HijelBLEMouse* _parent;
    };

    class InputReportCallbacks : public NimBLECharacteristicCallbacks {
    public:
        explicit InputReportCallbacks(HijelBLEMouse* parent) : _parent(parent) {}

        void onSubscribe(
            NimBLECharacteristic* pCharacteristic,
            NimBLEConnInfo& connInfo,
            uint16_t subValue
        ) override;

    private:
        HijelBLEMouse* _parent;
    };

    ServerCallbacks* _pServerCallbacks = nullptr;
    InputReportCallbacks _inputReportCallbacks;
};
