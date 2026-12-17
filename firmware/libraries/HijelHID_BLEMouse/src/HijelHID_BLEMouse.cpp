
/**
 * HijelHID_BLEMouse.cpp
 *
 * Implementation of the HijelHID_BLEMouse library.
 * Built on NimBLE-Arduino 2.x.
 *
 * Copyright (c) 2026 Hijel. All rights reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 */

#include "HijelHID_BLEMouse.h"
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <Arduino.h>

// ---------------------------------------------------------------------------
// TX power mapping: user scale 1–8 → dBm
// ---------------------------------------------------------------------------
static const int8_t kTxPowerTable[8] = {
    -12, -9, -6, -3, 0, 3, 6, 9
};

// ---------------------------------------------------------------------------
// Internal log helper
// ---------------------------------------------------------------------------

void HijelBLEMouse::_log(HIDLogLevel level, const char* fmt, ...) const {
    if (_logLevel < level) return;

    Serial.print("[BLEMouse] ");

    va_list args;
    va_start(args, fmt);

    char buf[128];
    vsnprintf(buf, sizeof(buf), fmt, args);

    va_end(args);
    Serial.println(buf);
}

// ---------------------------------------------------------------------------
// Constructor
// ---------------------------------------------------------------------------

HijelBLEMouse::HijelBLEMouse(
    const char* deviceName,
    const char* manufacturer,
    uint8_t batteryLevel,
    uint8_t buttonCount,
    bool horizontalScroll)
    : _deviceName(deviceName),
      _manufacturer(manufacturer),
      _batteryLevel(batteryLevel),
      _buttonCount(buttonCount == 5 ? 5 : 3),
      _horizontalScroll(horizontalScroll),
      _inputReportCallbacks(this)
{
}

// ---------------------------------------------------------------------------
// begin() — initialise BLE stack, services, and advertising
// ---------------------------------------------------------------------------

void HijelBLEMouse::begin() {

    NimBLEDevice::init(_deviceName);

    _applyTxPower();

    // Security
    if (_securityMode == HIDSecurity::Passkey) {
        NimBLEDevice::setSecurityAuth(
            BLE_SM_PAIR_AUTHREQ_BOND |
            BLE_SM_PAIR_AUTHREQ_MITM |
            BLE_SM_PAIR_AUTHREQ_SC
        );

        NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_YESNO);

    } else {
        NimBLEDevice::setSecurityAuth(
            BLE_SM_PAIR_AUTHREQ_BOND |
            BLE_SM_PAIR_AUTHREQ_SC
        );

        NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
    }

    // Create the ONE existing BLE server
    _pServer = NimBLEDevice::createServer();

    _pServerCallbacks = new ServerCallbacks(this);

    _pServer->setCallbacks(_pServerCallbacks);
    _pServer->advertiseOnDisconnect(false);

    // HID device creates HID Service, Battery Service,
    // and Device Information Service
    _pHIDDevice = new NimBLEHIDDevice(_pServer);

    _pHIDDevice->setManufacturer(_manufacturer);
    _pHIDDevice->setPnp(0x02, 0x05AC, 0x0000, 0x0001);
    _pHIDDevice->setHidInfo(0x00, 0x02);

    // Build and load report descriptor
    uint8_t reportDesc[192];
    uint16_t reportDescLen = 0;

    _buildReportDescriptor(reportDesc, &reportDescLen);

    _pHIDDevice->setReportMap(reportDesc, reportDescLen);

    // Single input report characteristic for all modes
    _pInputReport = _pHIDDevice->getInputReport(
        (_horizontalScroll || _keyboardEnabled)
            ? MOUSE_REPORT_ID_MOUSE
            : 0
    );

    if (_pInputReport) {
        _pInputReport->setCallbacks(&_inputReportCallbacks);
    }

    if (_keyboardEnabled) {
        _pKeyboardInputReport = _pHIDDevice->getInputReport(
            HID_REPORT_ID_KEYBOARD
        );
    }

    if (_consumerControlEnabled) {
        _pConsumerInputReport = _pHIDDevice->getInputReport(
            HID_REPORT_ID_CONSUMER
        );
    }

    _pHIDDevice->setBatteryLevel(_batteryLevel);

    // -----------------------------------------------------------------------
    // CUSTOM TRACKPAD GATT SERVICE
    // -----------------------------------------------------------------------

    NimBLEService* trackpadService =
        _pServer->createService(
            "12345678-1234-1234-1234-1234567890AB"
        );

    NimBLECharacteristic* statusCharacteristic =
        trackpadService->createCharacteristic(
            "12345678-1234-1234-1234-1234567890AC",
            NIMBLE_PROPERTY::READ
        );

    // Sensitivity characteristic (READ + WRITE)
    _pSensitivityCharacteristic =
        trackpadService->createCharacteristic(
            "12345678-1234-1234-1234-1234567890AD",
            NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE
        );

    statusCharacteristic->setValue("Trackpad Ready");
    _pSensitivityCharacteristic->setValue("1.4");

    _pGestureConfigurationCharacteristic =
        trackpadService->createCharacteristic(
            "12345678-1234-1234-1234-1234567890AE",
            NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE
        );
    _pGestureConfigurationCharacteristic->setValue(
        std::string("\x01\x00\x00", 3)
    );

    _pGestureCapabilitiesCharacteristic =
        trackpadService->createCharacteristic(
            "12345678-1234-1234-1234-1234567890AF",
            NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY
        );
    const uint8_t initialCapabilities[] = {1, 5, 0, 0};
    _pGestureCapabilitiesCharacteristic->setValue(
        initialCapabilities, sizeof(initialCapabilities)
    );

    // Read-only snapshot of the active gesture configuration.
    trackpadService->createCharacteristic(
        "12345678-1234-1234-1234-1234567890B0",
        NIMBLE_PROPERTY::READ
    );

    // Start GATT services
    if (!_pServer->start()) {
        Serial.println("[BLE] GATT server startup: FAILED");
        return;
    }
    // -----------------------------------------------------------------------
    // Advertising
    // -----------------------------------------------------------------------

    NimBLEAdvertising* pAdv = NimBLEDevice::getAdvertising();

    pAdv->setAppearance(0x03C2);
    pAdv->setName(_deviceName);

    pAdv->addServiceUUID(
        _pHIDDevice->getHidService()->getUUID()
    );

    pAdv->addServiceUUID(
        _pHIDDevice->getBatteryService()->getUUID()
    );

    // Advertise our custom Trackpad service
    pAdv->addServiceUUID(
        "12345678-1234-1234-1234-1234567890AB"
    );

    pAdv->enableScanResponse(true);

    bool advertisingStarted = pAdv->start();

    Serial.printf(
        "[BLE] Advertising start: %s\n",
        advertisingStarted ? "SUCCESS" : "FAILED"
    );

    _log(
        HIDLogLevel::Normal,
        "Advertising started as \"%s\"",
        _deviceName
    );

    // Send task
    xTaskCreate(
        _sendTaskEntry,
        "BLEMouseSend",
        4096,
        this,
        5,
        &_sendTaskHandle
    );
}

// ---------------------------------------------------------------------------
// Custom GATT access
// ---------------------------------------------------------------------------

NimBLEServer* HijelBLEMouse::getServer() {
    return _pServer;
}

NimBLECharacteristic* HijelBLEMouse::getSensitivityCharacteristic() {
    return _pSensitivityCharacteristic;
}

NimBLECharacteristic* HijelBLEMouse::getGestureConfigurationCharacteristic() {
    return _pGestureConfigurationCharacteristic;
}

NimBLECharacteristic* HijelBLEMouse::getGestureCapabilitiesCharacteristic() {
    return _pGestureCapabilitiesCharacteristic;
}

void HijelBLEMouse::enableKeyboard() {
    _keyboardEnabled = true;
}

void HijelBLEMouse::enableConsumerControl() {
    _consumerControlEnabled = true;
}

// ---------------------------------------------------------------------------
// Configuration setters
// ---------------------------------------------------------------------------

void HijelBLEMouse::setUpdateRate(HIDRate rate) {
    _updateRate = rate;
}

void HijelBLEMouse::setTxPower(uint8_t level) {
    if (level == 0) level = 1;
    if (level > 8) level = 8;

    _txPowerLevel = level;

    if (NimBLEDevice::isInitialized()) {
        _applyTxPower();
    }
}

void HijelBLEMouse::setBatteryLevel(uint8_t percent) {
    _batteryLevel = percent;

    if (_pHIDDevice) {
        _pHIDDevice->setBatteryLevel(percent, true);
    }
}

void HijelBLEMouse::setSecurityMode(HIDSecurity mode) {
    _securityMode = mode;
}

void HijelBLEMouse::setPasskeyCallback(
    void (*callback)(uint32_t passkey)) {
    _passkeyCallback = callback;
}

void HijelBLEMouse::setLogLevel(HIDLogLevel level) {
    _logLevel = level;
}

// ---------------------------------------------------------------------------
// Base layer — state setters (ISR-safe)
// ---------------------------------------------------------------------------

void HijelBLEMouse::move(int16_t dx, int16_t dy) {
    int8_t cx = _clampInt8(dx);
    int8_t cy = _clampInt8(dy);

    uint32_t now = millis();

    portENTER_CRITICAL_ISR(&_spinlock);

    _state.x = cx;
    _state.y = cy;
    _lastInputTime = now;

    portEXIT_CRITICAL_ISR(&_spinlock);
}

void HijelBLEMouse::addScroll(int8_t dz) {
    uint32_t now = millis();

    portENTER_CRITICAL_ISR(&_spinlock);

    _remainingScroll += dz;
    _lastInputTime = now;

    portEXIT_CRITICAL_ISR(&_spinlock);
}

void HijelBLEMouse::addScrollH(int8_t dz) {
    if (!_horizontalScroll) return;

    uint32_t now = millis();

    portENTER_CRITICAL_ISR(&_spinlock);

    _remainingScrollH += dz;
    _lastInputTime = now;

    portEXIT_CRITICAL_ISR(&_spinlock);
}

void HijelBLEMouse::setButton(MouseButton button, bool pressed) {
    uint32_t now = millis();

    portENTER_CRITICAL_ISR(&_spinlock);

    if (pressed) {
        _state.buttons |= (uint8_t)button;
    } else {
        _state.buttons &= ~(uint8_t)button;
    }

    _lastInputTime = now;

    portEXIT_CRITICAL_ISR(&_spinlock);
}

void HijelBLEMouse::setButtons(uint8_t mask) {
    uint32_t now = millis();

    portENTER_CRITICAL_ISR(&_spinlock);

    _state.buttons = mask;
    _lastInputTime = now;

    portEXIT_CRITICAL_ISR(&_spinlock);
}

// ---------------------------------------------------------------------------
// Base layer — status
// ---------------------------------------------------------------------------

bool HijelBLEMouse::sendKeyboardShortcut(
    uint8_t modifiers,
    uint8_t keyCode) {

    if (!_pKeyboardInputReport || (keyCode == 0 && modifiers == 0)) {
        _log(HIDLogLevel::Normal, "Keyboard shortcut unavailable");
        return false;
    }

    uint16_t connHandle;
    if (!_getHIDConnHandle(connHandle)) {
        _log(HIDLogLevel::Normal, "Keyboard shortcut skipped: no active HID peer");
        return false;
    }

    portENTER_CRITICAL(&_spinlock);
    _lastInputTime = millis();
    portEXIT_CRITICAL(&_spinlock);

    const uint8_t pressReport[8] = {
        modifiers, 0, keyCode, 0, 0, 0, 0, 0
    };

    const bool pressSent = _pKeyboardInputReport->notify(
        pressReport, sizeof(pressReport), connHandle
    );
    if (!pressSent) {
        _log(
            HIDLogLevel::Normal,
            "Keyboard shortcut press notification failed (handle=%u)",
            (unsigned)connHandle
        );
    }

    vTaskDelay(pdMS_TO_TICKS(15));

    const uint8_t releaseReport[8] = {};
    bool releaseSent = _pKeyboardInputReport->notify(
        releaseReport, sizeof(releaseReport), connHandle
    );
    if (!releaseSent) {
        vTaskDelay(pdMS_TO_TICKS(15));
        releaseSent = _pKeyboardInputReport->notify(
            releaseReport, sizeof(releaseReport), connHandle
        );
    }
    if (!releaseSent) {
        _log(
            HIDLogLevel::Normal,
            "Keyboard shortcut release notification failed (handle=%u)",
            (unsigned)connHandle
        );
    }

    return pressSent && releaseSent;
}

bool HijelBLEMouse::sendConsumerControl(uint16_t usageCode) {
    if (!_pConsumerInputReport || usageCode == 0) {
        _log(HIDLogLevel::Normal, "Consumer control unavailable");
        return false;
    }

    uint16_t connHandle;
    if (!_getHIDConnHandle(connHandle)) {
        _log(HIDLogLevel::Normal, "Consumer control skipped: no active HID peer");
        return false;
    }

    portENTER_CRITICAL(&_spinlock);
    _lastInputTime = millis();
    portEXIT_CRITICAL(&_spinlock);

    const uint8_t pressReport[2] = {
        static_cast<uint8_t>(usageCode & 0xFF),
        static_cast<uint8_t>((usageCode >> 8) & 0xFF)
    };
    const uint8_t releaseReport[2] = {0, 0};
    const bool pressSent = _pConsumerInputReport->notify(
        pressReport, sizeof(pressReport), connHandle
    );

    vTaskDelay(pdMS_TO_TICKS(15));

    bool releaseSent = _pConsumerInputReport->notify(
        releaseReport, sizeof(releaseReport), connHandle
    );
    if (!releaseSent) {
        vTaskDelay(pdMS_TO_TICKS(15));
        releaseSent = _pConsumerInputReport->notify(
            releaseReport, sizeof(releaseReport), connHandle
        );
    }

    if (!pressSent || !releaseSent) {
        _log(
            HIDLogLevel::Normal,
            "Consumer control report failed (handle=%u press=%s release=%s)",
            (unsigned)connHandle,
            pressSent ? "sent" : "failed",
            releaseSent ? "sent" : "failed"
        );
    }

    return pressSent && releaseSent;
}

bool HijelBLEMouse::isConnected() {
    portENTER_CRITICAL(&_spinlock);
    bool connected = _connected;
    portEXIT_CRITICAL(&_spinlock);
    return connected;
}

bool HijelBLEMouse::isPaired() {
    portENTER_CRITICAL(&_spinlock);
    bool paired = _paired;
    portEXIT_CRITICAL(&_spinlock);
    return paired;
}

bool HijelBLEMouse::isBonded() {
    return NimBLEDevice::getNumBonds() > 0;
}

void HijelBLEMouse::clearBonds() {
    int numBonds = NimBLEDevice::getNumBonds();

    _log(HIDLogLevel::Normal, "Clearing %d bond(s)", numBonds);

    for (int i = numBonds - 1; i >= 0; i--) {
        NimBLEAddress addr = NimBLEDevice::getBondedAddress(i);
        NimBLEDevice::deleteBond(addr);
    }
}

uint32_t HijelBLEMouse::getIdleTime() {
    portENTER_CRITICAL(&_spinlock);
    uint32_t lastInputTime = _lastInputTime;
    portEXIT_CRITICAL(&_spinlock);
    return millis() - lastInputTime;
}

// ---------------------------------------------------------------------------
// Sleep helpers
// ---------------------------------------------------------------------------

void HijelBLEMouse::beforeSleep() {
    _log(HIDLogLevel::Normal, "beforeSleep: stopping send task");

    if (_sendTaskHandle) {
        _stopSendTask = true;

        while (_sendTaskHandle != nullptr) {
            vTaskDelay(pdMS_TO_TICKS(10));
        }

        _stopSendTask = false;
    }

    uint16_t connHandle;
    if (_getHIDConnHandle(connHandle) && _pServer) {
        _pServer->updateConnParams(
            connHandle,
            _idleInterval,
            _idleInterval,
            _idleLatency,
            _connTimeout
        );

        vTaskDelay(pdMS_TO_TICKS(50));
    }

    NimBLEDevice::deinit(false);

    _log(HIDLogLevel::Normal, "beforeSleep: NimBLE stopped");
}

void HijelBLEMouse::afterWake() {
    _log(HIDLogLevel::Normal, "afterWake: reinitialising");

    _connected = false;
    _paired = false;
    _connHandle = BLE_HS_CONN_HANDLE_NONE;
    _connState = HijelBLEMouse::ConnState::Disconnected;

    for (size_t i = 0; i < CONFIG_BT_NIMBLE_MAX_CONNECTIONS; i++) {
        _peers[i] = PeerState{};
    }

    delete _pServerCallbacks;

    _pServerCallbacks = nullptr;
    _pServer = nullptr;
    _pHIDDevice = nullptr;
    _pInputReport = nullptr;
    _pKeyboardInputReport = nullptr;
    _pConsumerInputReport = nullptr;
    _pSensitivityCharacteristic = nullptr;
    _pGestureConfigurationCharacteristic = nullptr;
    _pGestureCapabilitiesCharacteristic = nullptr;

    begin();
}

// ---------------------------------------------------------------------------
// Macro layer
// ---------------------------------------------------------------------------

void HijelBLEMouse::moveTo(
    int16_t dx,
    int16_t dy,
    uint32_t durationMs) {

    if (dx == 0 && dy == 0) return;

    uint16_t intervalMs = _reportIntervalMs();

    int32_t absX = (dx > 0) ? dx : -dx;
    int32_t absY = (dy > 0) ? dy : -dy;

    uint32_t totalSteps;

    if (durationMs == 0) {
        uint32_t stepsX = (absX + 126) / 127;
        uint32_t stepsY = (absY + 126) / 127;

        totalSteps = (stepsX > stepsY) ? stepsX : stepsY;

        if (totalSteps == 0) totalSteps = 1;

    } else {
        totalSteps = durationMs / intervalMs;

        if (totalSteps == 0) totalSteps = 1;
    }

    portENTER_CRITICAL(&_spinlock);

    _moveBufHead = 0;
    _moveBufTail = 0;
    _moveBufCount = 0;

    portEXIT_CRITICAL(&_spinlock);

    int8_t stepX = 0, stepY = 0;
    int8_t remX = 0, remY = 0;

    uint32_t spacingX = 1, spacingY = 1;

    if (dx != 0) {
        if (absX >= (int32_t)totalSteps) {
            int32_t chunk = absX / totalSteps;

            if (chunk > 127) chunk = 127;

            stepX = (dx > 0) ? (int8_t)chunk : -(int8_t)chunk;

            int32_t covered = chunk * (totalSteps - 1);
            int32_t left = absX - covered;

            if (left > 127) left = 127;

            remX = (dx > 0) ? (int8_t)left : -(int8_t)left;
            spacingX = 1;

        } else {
            stepX = (dx > 0) ? 1 : -1;
            remX = stepX;

            spacingX = totalSteps / absX;

            if (spacingX == 0) spacingX = 1;
        }
    }

    if (dy != 0) {
        if (absY >= (int32_t)totalSteps) {
            int32_t chunk = absY / totalSteps;

            if (chunk > 127) chunk = 127;

            stepY = (dy > 0) ? (int8_t)chunk : -(int8_t)chunk;

            int32_t covered = chunk * (totalSteps - 1);
            int32_t left = absY - covered;

            if (left > 127) left = 127;

            remY = (dy > 0) ? (int8_t)left : -(int8_t)left;
            spacingY = 1;

        } else {
            stepY = (dy > 0) ? 1 : -1;
            remY = stepY;

            spacingY = totalSteps / absY;

            if (spacingY == 0) spacingY = 1;
        }
    }

    uint32_t stepsQueued = 0;

    while (stepsQueued < totalSteps) {
        portENTER_CRITICAL(&_spinlock);

        while (
            stepsQueued < totalSteps &&
            _moveBufCount < MOUSE_MOVE_BUFFER_SIZE
        ) {
            uint32_t step = stepsQueued + 1;
            bool isFinal = (stepsQueued == totalSteps - 1);

            int8_t ex, ey;

            if (isFinal) {
                ex = remX;
                ey = remY;
            } else {
                ex = (
                    (spacingX == 1) || (step % spacingX == 0)
                ) ? stepX : 0;

                ey = (
                    (spacingY == 1) || (step % spacingY == 0)
                ) ? stepY : 0;
            }

            _moveBufPush(ex, ey);
            stepsQueued++;
        }

        portEXIT_CRITICAL(&_spinlock);

        if (stepsQueued < totalSteps) {
            vTaskDelay(pdMS_TO_TICKS(intervalMs));
        }
    }

    bool bufferEmpty = false;

    while (!bufferEmpty) {
        portENTER_CRITICAL(&_spinlock);

        bufferEmpty = (_moveBufCount == 0);

        portEXIT_CRITICAL(&_spinlock);

        if (!bufferEmpty) {
            vTaskDelay(pdMS_TO_TICKS(intervalMs));
        }
    }
}

void HijelBLEMouse::scroll(int16_t dz) {
    uint32_t now = millis();

    portENTER_CRITICAL(&_spinlock);

    _remainingScroll += dz;
    _lastInputTime = now;

    portEXIT_CRITICAL(&_spinlock);
}

void HijelBLEMouse::scrollH(int16_t dz) {
    if (!_horizontalScroll) return;

    uint32_t now = millis();

    portENTER_CRITICAL(&_spinlock);

    _remainingScrollH += dz;
    _lastInputTime = now;

    portEXIT_CRITICAL(&_spinlock);
}

void HijelBLEMouse::press(MouseButton button) {
    setButton(button, true);
}

void HijelBLEMouse::release(MouseButton button) {
    setButton(button, false);
}

void HijelBLEMouse::releaseAll() {
    setButtons(0x00);
}

void HijelBLEMouse::click(
    MouseButton button,
    uint16_t releaseDelay_ms) {

    uint16_t d = (releaseDelay_ms == 0)
        ? 2 * _reportIntervalMs()
        : releaseDelay_ms;

    press(button);
    vTaskDelay(pdMS_TO_TICKS(d));
    release(button);
}

void HijelBLEMouse::doubleClick(
    MouseButton button,
    uint16_t releaseDelay_ms,
    uint16_t betweenDelay_ms) {

    uint16_t rel = (releaseDelay_ms == 0)
        ? 2 * _reportIntervalMs()
        : releaseDelay_ms;

    uint16_t btwn = (betweenDelay_ms == 0)
        ? 2 * _reportIntervalMs()
        : betweenDelay_ms;

    press(button);
    vTaskDelay(pdMS_TO_TICKS(rel));
    release(button);

    vTaskDelay(pdMS_TO_TICKS(btwn));

    press(button);
    vTaskDelay(pdMS_TO_TICKS(rel));
    release(button);
}

// ---------------------------------------------------------------------------
// Send task
// ---------------------------------------------------------------------------

void HijelBLEMouse::_sendTaskEntry(void* arg) {
    static_cast<HijelBLEMouse*>(arg)->_sendTask();
}

void HijelBLEMouse::_sendTask() {
    TickType_t lastWake = xTaskGetTickCount();

    while (!_stopSendTask) {
        uint16_t intervalMs = _reportIntervalMs();

        vTaskDelayUntil(
            &lastWake,
            pdMS_TO_TICKS(intervalMs)
        );

        if (_stopSendTask) break;
        uint16_t connHandle;
        if (!_getHIDConnHandle(connHandle)) continue;

        _drainAccumulators();
        _sendReport();

        uint32_t idle = getIdleTime();
        ConnState connState;
        portENTER_CRITICAL(&_spinlock);
        connState = _connState;
        portEXIT_CRITICAL(&_spinlock);

        if (
            connState == HijelBLEMouse::ConnState::Active &&
            idle >= _idleThreshold
        ) {
            bool changedState = false;
            portENTER_CRITICAL(&_spinlock);
            if (_connState == HijelBLEMouse::ConnState::Active) {
                _connState = HijelBLEMouse::ConnState::Idle;
                changedState = true;
            }
            portEXIT_CRITICAL(&_spinlock);

            if (changedState) {
                _updateConnParams(
                    _idleInterval,
                    _idleInterval,
                    _idleLatency,
                    _connTimeout
                );

                _log(HIDLogLevel::Verbose, "Idle: latency=%d", _idleLatency);
            }

        } else if (
            connState == HijelBLEMouse::ConnState::Idle &&
            idle < _idleThreshold
        ) {
            bool changedState = false;
            portENTER_CRITICAL(&_spinlock);
            if (_connState == HijelBLEMouse::ConnState::Idle) {
                _connState = HijelBLEMouse::ConnState::Active;
                changedState = true;
            }
            portEXIT_CRITICAL(&_spinlock);

            if (changedState) {
                _updateConnParams(
                    (uint16_t)_updateRate,
                    (uint16_t)_updateRate,
                    0,
                    _connTimeout
                );

                _log(
                    HIDLogLevel::Verbose,
                    "Active: interval=%d",
                    (uint16_t)_updateRate
                );
            }
        }
    }

    _sendTaskHandle = nullptr;
    vTaskDelete(nullptr);
}

// ---------------------------------------------------------------------------
// Internal: send one HID report
// ---------------------------------------------------------------------------

void HijelBLEMouse::_sendReport() {
    if (!_pInputReport) return;

    uint16_t connHandle;
    if (!_getHIDConnHandle(connHandle)) return;

    InputState snap;

    portENTER_CRITICAL(&_spinlock);

    snap = _state;

    _state.x = 0;
    _state.y = 0;
    _state.scrollV = 0;
    _state.scrollH = 0;

    portEXIT_CRITICAL(&_spinlock);

    if (_horizontalScroll) {
        uint8_t mouseData[5] = {
            snap.buttons,
            (uint8_t)snap.x,
            (uint8_t)snap.y,
            (uint8_t)snap.scrollV,
            (uint8_t)snap.scrollH
        };

        _pInputReport->notify(mouseData, sizeof(mouseData), connHandle);

        _log(
            HIDLogLevel::Verbose,
            "report B:%02X X:%d Y:%d Vscr:%d Hscr:%d",
            snap.buttons,
            snap.x,
            snap.y,
            snap.scrollV,
            snap.scrollH
        );

    } else {
        uint8_t data[4] = {
            snap.buttons,
            (uint8_t)snap.x,
            (uint8_t)snap.y,
            (uint8_t)snap.scrollV
        };

        _pInputReport->notify(data, sizeof(data), connHandle);

        _log(
            HIDLogLevel::Verbose,
            "report B:%02X X:%d Y:%d Vscr:%d",
            snap.buttons,
            snap.x,
            snap.y,
            snap.scrollV
        );
    }
}

// ---------------------------------------------------------------------------
// Internal: drain scroll accumulators
// ---------------------------------------------------------------------------

void HijelBLEMouse::_drainAccumulators() {
    uint32_t now = millis();

    portENTER_CRITICAL(&_spinlock);

    if (_moveBufCount > 0) {
        _moveBufPop();
        _lastInputTime = now;
    }

    if (_remainingScroll != 0) {
        _state.scrollV += _clampDrain(_remainingScroll);
        _lastInputTime = now;
    }

    if (_horizontalScroll && _remainingScrollH != 0) {
        _state.scrollH += _clampDrain(_remainingScrollH);
        _lastInputTime = now;
    }

    portEXIT_CRITICAL(&_spinlock);
}

// ---------------------------------------------------------------------------
// Internal: move buffer
// ---------------------------------------------------------------------------

bool HijelBLEMouse::_moveBufPush(int8_t x, int8_t y) {
    if (_moveBufCount >= MOUSE_MOVE_BUFFER_SIZE) return false;

    _moveBuffer[_moveBufTail].x = x;
    _moveBuffer[_moveBufTail].y = y;

    _moveBufTail = (_moveBufTail + 1) % MOUSE_MOVE_BUFFER_SIZE;
    _moveBufCount++;

    return true;
}

void HijelBLEMouse::_moveBufPop() {
    if (_moveBufCount == 0) return;

    _state.x = _moveBuffer[_moveBufHead].x;
    _state.y = _moveBuffer[_moveBufHead].y;

    _moveBufHead = (_moveBufHead + 1) % MOUSE_MOVE_BUFFER_SIZE;
    _moveBufCount--;
}

// ---------------------------------------------------------------------------
// Internal: clamp helpers
// ---------------------------------------------------------------------------

int8_t HijelBLEMouse::_clampDrain(int32_t& acc) {
    int8_t chunk;

    if (acc > 127) {
        chunk = 127;
    } else if (acc < -127) {
        chunk = -127;
    } else {
        chunk = (int8_t)acc;
    }

    acc -= chunk;

    return chunk;
}

int8_t HijelBLEMouse::_clampInt8(int16_t value) {
    if (value > 127) return 127;
    if (value < -127) return -127;

    return (int8_t)value;
}

// ---------------------------------------------------------------------------
// Internal: update BLE connection parameters
// ---------------------------------------------------------------------------

void HijelBLEMouse::_updateConnParams(
    uint16_t minInterval,
    uint16_t maxInterval,
    uint16_t latency,
    uint16_t timeout) {

    uint16_t connHandle;
    if (!_pServer || !_getHIDConnHandle(connHandle)) return;

    _pServer->updateConnParams(
        connHandle,
        minInterval,
        maxInterval,
        latency,
        timeout
    );
}

// ---------------------------------------------------------------------------
// Internal: apply TX power
// ---------------------------------------------------------------------------

void HijelBLEMouse::_applyTxPower() {
    NimBLEDevice::setPower(_txLevelToDbm(_txPowerLevel));
}

int8_t HijelBLEMouse::_txLevelToDbm(uint8_t level) {
    if (level == 0) level = 1;
    if (level > 8) level = 8;

    return kTxPowerTable[level - 1];
}

// ---------------------------------------------------------------------------
// Internal: report interval
// ---------------------------------------------------------------------------

uint16_t HijelBLEMouse::_reportIntervalMs() const {
    return (uint16_t)(((uint32_t)_updateRate * 5) / 4);
}

// ---------------------------------------------------------------------------
// Internal: build HID report descriptor
// ---------------------------------------------------------------------------

void HijelBLEMouse::_writePointerBlock(uint8_t*& p) {
    *p++ = 0x09; *p++ = 0x01;
    *p++ = 0xA1; *p++ = 0x00;

    *p++ = 0x05; *p++ = 0x09;
    *p++ = 0x19; *p++ = 0x01;

    if (_buttonCount >= 5) {
        *p++ = 0x29; *p++ = 0x05;
        *p++ = 0x95; *p++ = 0x05;
    } else {
        *p++ = 0x29; *p++ = 0x03;
        *p++ = 0x95; *p++ = 0x03;
    }

    *p++ = 0x15; *p++ = 0x00;
    *p++ = 0x25; *p++ = 0x01;
    *p++ = 0x75; *p++ = 0x01;
    *p++ = 0x81; *p++ = 0x02;

    uint8_t btnPad = (_buttonCount >= 5) ? 3 : 5;

    *p++ = 0x95; *p++ = btnPad;
    *p++ = 0x75; *p++ = 0x01;
    *p++ = 0x81; *p++ = 0x03;

    *p++ = 0x05; *p++ = 0x01;
    *p++ = 0x09; *p++ = 0x30;
    *p++ = 0x09; *p++ = 0x31;
    *p++ = 0x09; *p++ = 0x38;
    *p++ = 0x15; *p++ = 0x81;
    *p++ = 0x25; *p++ = 0x7F;
    *p++ = 0x75; *p++ = 0x08;
    *p++ = 0x95; *p++ = 0x03;
    *p++ = 0x81; *p++ = 0x06;
}

void HijelBLEMouse::_buildReportDescriptor(
    uint8_t* buf,
    uint16_t* len) {

    uint8_t* p = buf;

    *p++ = 0x05; *p++ = 0x01;
    *p++ = 0x09; *p++ = 0x02;
    *p++ = 0xA1; *p++ = 0x01;

    if (_horizontalScroll) {
        *p++ = 0x85; *p++ = MOUSE_REPORT_ID_MOUSE;

        _writePointerBlock(p);

        *p++ = 0x05; *p++ = 0x0C;
        *p++ = 0x0A; *p++ = 0x38; *p++ = 0x02;
        *p++ = 0x15; *p++ = 0x81;
        *p++ = 0x25; *p++ = 0x7F;
        *p++ = 0x75; *p++ = 0x08;
        *p++ = 0x95; *p++ = 0x01;
        *p++ = 0x81; *p++ = 0x06;

        *p++ = 0xC0;

    } else {
        if (_keyboardEnabled) {
            *p++ = 0x85; *p++ = MOUSE_REPORT_ID_MOUSE;
        }
        _writePointerBlock(p);
        *p++ = 0xC0;
    }

    *p++ = 0xC0;

    if (_keyboardEnabled) {
        *p++ = 0x05; *p++ = 0x01;
        *p++ = 0x09; *p++ = 0x06;
        *p++ = 0xA1; *p++ = 0x01;
        *p++ = 0x85; *p++ = HID_REPORT_ID_KEYBOARD;
        *p++ = 0x05; *p++ = 0x07;
        *p++ = 0x19; *p++ = 0xE0;
        *p++ = 0x29; *p++ = 0xE7;
        *p++ = 0x15; *p++ = 0x00;
        *p++ = 0x25; *p++ = 0x01;
        *p++ = 0x75; *p++ = 0x01;
        *p++ = 0x95; *p++ = 0x08;
        *p++ = 0x81; *p++ = 0x02;
        *p++ = 0x95; *p++ = 0x01;
        *p++ = 0x75; *p++ = 0x08;
        *p++ = 0x81; *p++ = 0x01;
        *p++ = 0x95; *p++ = 0x06;
        *p++ = 0x75; *p++ = 0x08;
        *p++ = 0x15; *p++ = 0x00;
        *p++ = 0x25; *p++ = 0x65;
        *p++ = 0x05; *p++ = 0x07;
        *p++ = 0x19; *p++ = 0x00;
        *p++ = 0x29; *p++ = 0x65;
        *p++ = 0x81; *p++ = 0x00;
        *p++ = 0xC0;
    }

    if (_consumerControlEnabled) {
        *p++ = 0x05; *p++ = 0x0C;
        *p++ = 0x09; *p++ = 0x01;
        *p++ = 0xA1; *p++ = 0x01;
        *p++ = 0x85; *p++ = HID_REPORT_ID_CONSUMER;
        *p++ = 0x15; *p++ = 0x00;
        *p++ = 0x26; *p++ = 0xFF; *p++ = 0x03;
        *p++ = 0x19; *p++ = 0x00;
        *p++ = 0x2A; *p++ = 0xFF; *p++ = 0x03;
        *p++ = 0x75; *p++ = 0x10;
        *p++ = 0x95; *p++ = 0x01;
        *p++ = 0x81; *p++ = 0x00;
        *p++ = 0xC0;
    }

    *len = (uint16_t)(p - buf);
}

// ---------------------------------------------------------------------------
// NimBLE server callbacks
// ---------------------------------------------------------------------------

HijelBLEMouse::PeerState* HijelBLEMouse::_findPeer(uint16_t connHandle) {
    for (size_t i = 0; i < CONFIG_BT_NIMBLE_MAX_CONNECTIONS; i++) {
        if (_peers[i].connHandle == connHandle) {
            return &_peers[i];
        }
    }

    return nullptr;
}

HijelBLEMouse::PeerState* HijelBLEMouse::_addPeer(
    uint16_t connHandle,
    bool encrypted) {

    PeerState* peer = _findPeer(connHandle);
    if (peer) {
        peer->encrypted = peer->encrypted || encrypted;
        return peer;
    }

    for (size_t i = 0; i < CONFIG_BT_NIMBLE_MAX_CONNECTIONS; i++) {
        if (_peers[i].connHandle == BLE_HS_CONN_HANDLE_NONE) {
            _peers[i].connHandle = connHandle;
            _peers[i].encrypted = encrypted;
            _peers[i].hidSubscribed = false;
            return &_peers[i];
        }
    }

    return nullptr;
}

void HijelBLEMouse::_removePeer(uint16_t connHandle) {
    PeerState* peer = _findPeer(connHandle);
    if (peer) {
        *peer = PeerState{};
    }
}

bool HijelBLEMouse::_hasActivePeers() const {
    for (size_t i = 0; i < CONFIG_BT_NIMBLE_MAX_CONNECTIONS; i++) {
        if (_peers[i].connHandle != BLE_HS_CONN_HANDLE_NONE) {
            return true;
        }
    }

    return false;
}

bool HijelBLEMouse::_getHIDConnHandle(uint16_t& connHandle) {
    portENTER_CRITICAL(&_spinlock);
    const bool paired = _paired;
    connHandle = _connHandle;
    portEXIT_CRITICAL(&_spinlock);

    return paired && connHandle != BLE_HS_CONN_HANDLE_NONE;
}

void HijelBLEMouse::_activateHIDPeer(PeerState& peer) {
    if (!peer.encrypted || !peer.hidSubscribed) return;

    bool activated = false;
    portENTER_CRITICAL(&_spinlock);
    if (
        (_connHandle == BLE_HS_CONN_HANDLE_NONE ||
         _connHandle == peer.connHandle) &&
        !(_paired && _connHandle == peer.connHandle)
    ) {
        _connHandle = peer.connHandle;
        _paired = true;
        _connState = ConnState::Active;
        _lastInputTime = millis();
        activated = true;
    }
    portEXIT_CRITICAL(&_spinlock);

    if (!activated) return;

    NimBLEDevice::getServer()->updateConnParams(
        peer.connHandle,
        (uint16_t)_updateRate,
        (uint16_t)_updateRate,
        0,
        _connTimeout
    );

    if (_pInputReport) {
        if (_horizontalScroll) {
            uint8_t data[5] = { 0, 0, 0, 0, 0 };
            _pInputReport->notify(data, sizeof(data), peer.connHandle);
        } else {
            uint8_t data[4] = { 0, 0, 0, 0 };
            _pInputReport->notify(data, sizeof(data), peer.connHandle);
        }
    }

    _log(
        HIDLogLevel::Normal,
        "HID host subscribed and authenticated handle=%d",
        peer.connHandle
    );
}

void HijelBLEMouse::_promoteHIDPeer() {
    PeerState* candidate = nullptr;
    portENTER_CRITICAL(&_spinlock);
    if (_connHandle == BLE_HS_CONN_HANDLE_NONE) {
        for (size_t i = 0; i < CONFIG_BT_NIMBLE_MAX_CONNECTIONS; i++) {
            PeerState& peer = _peers[i];
            if (peer.encrypted && peer.hidSubscribed) {
                _connHandle = peer.connHandle;
                _connState = ConnState::Connecting;
                candidate = &peer;
                break;
            }
        }
    }
    portEXIT_CRITICAL(&_spinlock);

    if (candidate) {
        _activateHIDPeer(*candidate);
    }
}

void HijelBLEMouse::_ensureAdvertising() {
    if (!_pServer) return;

    NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
    if (!pAdvertising) {
        _log(HIDLogLevel::Normal, "Advertising unavailable");
        return;
    }

    const uint8_t connectedCount = _pServer->getConnectedCount();
    if (connectedCount >= CONFIG_BT_NIMBLE_MAX_CONNECTIONS) {
        _log(
            HIDLogLevel::Verbose,
            "Advertising withheld at connection limit (%u/%u)",
            (unsigned)connectedCount,
            (unsigned)CONFIG_BT_NIMBLE_MAX_CONNECTIONS
        );
        return;
    }

    if (pAdvertising->isAdvertising()) return;

    if (!pAdvertising->start()) {
        _log(HIDLogLevel::Normal, "Failed to restart advertising");
    }
}

void HijelBLEMouse::_handleInputReportSubscription(
    uint16_t connHandle,
    bool encrypted,
    bool subscribed) {

    PeerState* peer = _findPeer(connHandle);
    if (!peer) {
        _log(
            HIDLogLevel::Normal,
            "Ignoring report subscription for unknown handle=%d",
            connHandle
        );
        return;
    }

    peer->encrypted = peer->encrypted || encrypted;
    peer->hidSubscribed = subscribed;

    if (!subscribed) {
        bool promotePeer = false;
        portENTER_CRITICAL(&_spinlock);
        if (_connHandle == connHandle) {
            _paired = false;
            _connHandle = BLE_HS_CONN_HANDLE_NONE;
            _connState = ConnState::Disconnected;
            promotePeer = true;
        }
        portEXIT_CRITICAL(&_spinlock);

        if (promotePeer) {
            _promoteHIDPeer();
        }
        return;
    }

    _activateHIDPeer(*peer);
}

void HijelBLEMouse::ServerCallbacks::onConnect(
    NimBLEServer* pServer,
    NimBLEConnInfo& connInfo) {

    const uint16_t connHandle = connInfo.getConnHandle();
    if (!_parent->_addPeer(connHandle, connInfo.isEncrypted())) {
        _parent->_log(
            HIDLogLevel::Normal,
            "No peer state available for handle=%d — disconnecting",
            connHandle
        );
        pServer->disconnect(connHandle);
        return;
    }

    portENTER_CRITICAL(&_parent->_spinlock);
    _parent->_connected = true;
    portEXIT_CRITICAL(&_parent->_spinlock);

    pServer->updateConnParams(
        connHandle,
        HijelBLEMouse::_connectInterval,
        HijelBLEMouse::_connectInterval,
        0,
        HijelBLEMouse::_connTimeout
    );

    _parent->_log(
        HIDLogLevel::Normal,
        "Connected handle=%d",
        connHandle
    );

    _parent->_ensureAdvertising();
}

void HijelBLEMouse::ServerCallbacks::onDisconnect(
    NimBLEServer* pServer,
    NimBLEConnInfo& connInfo,
    int reason) {

    const uint16_t connHandle = connInfo.getConnHandle();
    _parent->_removePeer(connHandle);
    const bool hasActivePeers = _parent->_hasActivePeers();
    bool promotePeer = false;
    portENTER_CRITICAL(&_parent->_spinlock);
    _parent->_connected = hasActivePeers;
    if (_parent->_connHandle == connHandle) {
        _parent->_paired = false;
        _parent->_connHandle = BLE_HS_CONN_HANDLE_NONE;
        _parent->_connState = HijelBLEMouse::ConnState::Disconnected;
        promotePeer = true;
    }
    portEXIT_CRITICAL(&_parent->_spinlock);

    if (promotePeer) {
        _parent->_promoteHIDPeer();
    }

    _parent->_log(
        HIDLogLevel::Normal,
        "Disconnected handle=%d reason=%d",
        connHandle,
        reason
    );
    _parent->_ensureAdvertising();
}

void HijelBLEMouse::ServerCallbacks::onAuthenticationComplete(
    NimBLEConnInfo& connInfo) {

    const uint16_t connHandle = connInfo.getConnHandle();
    PeerState* peer = _parent->_findPeer(connHandle);

    if (!connInfo.isEncrypted()) {
        if (peer && peer->hidSubscribed) {
            _parent->_log(
                HIDLogLevel::Normal,
                "HID authentication failed — disconnecting handle=%d",
                connHandle
            );

            NimBLEDevice::getServer()->disconnect(connHandle);
        } else {
            _parent->_log(
                HIDLogLevel::Normal,
                "Authentication incomplete for non-HID handle=%d; "
                "retaining GATT connection",
                connHandle
            );
        }

        return;
    }

    if (!peer) {
        _parent->_log(
            HIDLogLevel::Normal,
            "Authentication completed for untracked handle=%d",
            connHandle
        );
        return;
    }

    peer->encrypted = true;
    if (peer->hidSubscribed) {
        _parent->_activateHIDPeer(*peer);
    }

    _parent->_log(
        HIDLogLevel::Normal,
        "Authenticated handle=%d",
        connHandle
    );
}

void HijelBLEMouse::InputReportCallbacks::onSubscribe(
    NimBLECharacteristic* pCharacteristic,
    NimBLEConnInfo& connInfo,
    uint16_t subValue) {

    (void)pCharacteristic;
    _parent->_handleInputReportSubscription(
        connInfo.getConnHandle(),
        connInfo.isEncrypted(),
        (subValue & 0x0001) != 0
    );
}

uint32_t HijelBLEMouse::ServerCallbacks::onPassKeyDisplay() {
    _parent->_log(
        HIDLogLevel::Normal,
        "onPassKeyDisplay called"
    );

    return 0;
}

void HijelBLEMouse::ServerCallbacks::onConfirmPassKey(
    NimBLEConnInfo& connInfo,
    uint32_t pin) {

    if (_parent->_passkeyCallback) {
        _parent->_passkeyCallback(pin);

    } else {
        Serial.printf(
            "[BLEMouse] Passkey: %06lu — confirm on host\n",
            (unsigned long)pin
        );
    }

    _parent->_log(
        HIDLogLevel::Normal,
        "Passkey: %06lu — confirm on host",
        (unsigned long)pin
    );

    NimBLEDevice::injectConfirmPasskey(connInfo, true);
}
