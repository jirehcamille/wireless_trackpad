
import { useEffect, useMemo, useRef, useState } from 'react'
import './App.css'

import {
  DEFAULT_SETTINGS,
  createDefaultGestureProfile,
  loadSettings,
  saveSettings,
} from './services/settings'
import {
  describeGestureAction,
  encodeGestureConfiguration,
  GESTURE_TYPE_LABELS,
} from './services/gestureProtocol'

import {
  pointerSpeedLevelToSensitivity,
  sensitivityToPointerSpeedLevel,
  TrackpadDiscoveryError,
  logBluetoothDiagnostic,
  logBluetoothDiagnosticError,
} from './services/bluetooth'

import {
  connectDevice,
  disconnectDevice,
  hasReconnectableDevice,
  isDeviceConnected,
  reconnectAfterUnexpectedDisconnect,
  reconnectDevice,
  subscribeToDeviceUpdates,
  updateDeviceGestureConfiguration,
  updateDeviceSensitivity,
} from './services/deviceManager'

import { GestureSettings } from './components/GestureSettings'

import type { TrackpadDisconnectReason } from './services/deviceManager'

import type {
  TrackpadSettings,
  TrackpadDevice,
} from './types/device'

import type { GestureProfile } from './types/gestures'

type Page = 'Dashboard' | 'General Settings' | 'Gestures'
type ConnectionAction =
  | 'connecting'
  | 'reconnecting'
  | 'disconnecting'
  | null

function App() {
  const [activePage, setActivePage] = useState<Page>('Dashboard')

  const [settings, setSettings] =
    useState<TrackpadSettings>(loadSettings)
  const pointerSpeedRef = useRef(settings.pointerSpeed)
  const wasConnectedRef = useRef(false)
  const automaticReconnectAttemptedRef = useRef(false)
  const automaticReconnectPendingRef = useRef(false)
  const syncedGestureConfigurationRef = useRef('')

  const [device, setDevice] = useState<TrackpadDevice | null>(null)
  const [connectionAction, setConnectionAction] =
    useState<ConnectionAction>('reconnecting')
  const [connectionDiagnostic, setConnectionDiagnostic] = useState('')
  const [connectionError, setConnectionError] = useState('')

  const [cursorPosition, setCursorPosition] = useState({
    x: 342,
    y: 218,
  })

  useEffect(() => {
    saveSettings(settings)
  }, [settings])

  useEffect(() => {
    pointerSpeedRef.current = settings.pointerSpeed
  }, [settings.pointerSpeed])

  useEffect(() => {
    let active = true
    const unsubscribe = subscribeToDeviceUpdates(
      (
        nextDevice: TrackpadDevice | null,
        disconnectReason?: TrackpadDisconnectReason
      ) => {
        logBluetoothDiagnostic('React received manager state update', {
          state: nextDevice?.connectionStatus ?? 'disconnected',
          deviceName: nextDevice?.name,
          disconnectReason,
        })
        setDevice(nextDevice)

        if (nextDevice) {
          if (!automaticReconnectPendingRef.current) {
            automaticReconnectAttemptedRef.current = false
          }
          if (!wasConnectedRef.current) {
            const pointerSpeed = sensitivityToPointerSpeedLevel(
              nextDevice.sensitivity
            )
            pointerSpeedRef.current = pointerSpeed
            setSettings((previous) =>
              previous.pointerSpeed === pointerSpeed
                ? previous
                : { ...previous, pointerSpeed }
            )
          }
          wasConnectedRef.current = true
        } else if (wasConnectedRef.current) {
          wasConnectedRef.current = false
          if (disconnectReason === 'unexpected') {
            if (automaticReconnectAttemptedRef.current) {
              setConnectionError('Bluetooth connection was lost. Use Connect Device to reconnect.')
              return
            }

            automaticReconnectAttemptedRef.current = true
            automaticReconnectPendingRef.current = true
            setConnectionAction('reconnecting')
            setConnectionDiagnostic('')
            setConnectionError('')
            logBluetoothDiagnostic(
              'Unexpected disconnect; starting one controlled reconnect attempt'
            )

            void reconnectAfterUnexpectedDisconnect()
              .then((result) => {
                if (!active || result.status === 'connected') return

                setConnectionDiagnostic(
                  result.status === 'unsupported'
                    ? 'Automatic reconnect is unavailable in this browser. Use Connect Device.'
                    : 'The authorized ESP32 was not available. Use Connect Device to retry.'
                )
              })
              .catch((error: unknown) => {
                if (!active) return

                logBluetoothDiagnosticError(
                  'Automatic reconnect after disconnect failed',
                  error
                )
                if (error instanceof DOMException && error.name === 'AbortError') {
                  return
                }

                setConnectionError(
                  `Automatic GATT reconnect failed: ${
                    error instanceof Error
                      ? error.message
                      : 'Unknown Bluetooth error.'
                  } Use Connect Device to retry.`
                )
              })
              .finally(() => {
                automaticReconnectPendingRef.current = false
                if (active) {
                  setConnectionAction((current) =>
                    current === 'reconnecting' ? null : current
                  )
                }
              })
          }
        }
      }
    )

    return () => {
      active = false
      unsubscribe()
    }
  }, [])

  useEffect(() => {
    let active = true

    logBluetoothDiagnostic('Startup automatic reconnect started')
    void reconnectDevice()
      .then((result) => {
        if (!active) return

        logBluetoothDiagnostic('Startup automatic reconnect resolved', {
          result: result.status,
          companionGattConnected: isDeviceConnected(),
        })
        setConnectionError('')
        setConnectionDiagnostic(
          result.status === 'unsupported'
            ? 'Automatic reconnect is unavailable because this browser does not support Web Bluetooth getDevices(). Use Connect Device.'
            : result.status === 'not-found'
              ? 'No previously authorized ESP32 was found for this site. Use Connect Device to authorize it.'
              : ''
        )
      })
      .catch((error: unknown) => {
        if (!active) return

        logBluetoothDiagnosticError(
          'Startup automatic reconnect failed',
          error,
          { companionGattConnected: isDeviceConnected() }
        )
        if (error instanceof DOMException && error.name === 'AbortError') {
          return
        }

        setConnectionDiagnostic('')
        setConnectionError(
          hasReconnectableDevice()
            ? `An authorized ESP32 was found, but its GATT connection failed: ${
                error instanceof Error ? error.message : 'Unknown GATT error.'
              }`
            : `Unable to check for a previously authorized ESP32: ${
                error instanceof Error
                  ? error.message
                  : 'Unknown Bluetooth error.'
              }`
        )
      })
      .finally(() => {
        if (!active) return

        logBluetoothDiagnostic('Startup reconnect loading state cleared')
        setConnectionAction(null)
      })

    return () => {
      active = false
    }
  }, [])

  async function handleConnect() {
    logBluetoothDiagnostic('Connect Device handler started')
    setConnectionAction('connecting')
    setConnectionDiagnostic('')
    setConnectionError('')

    try {
      const connected = await connectDevice()
      logBluetoothDiagnostic('Connect Device handler resolved', {
        deviceName: connected.name,
        companionGattConnected: isDeviceConnected(),
      })
    } catch (error) {
      logBluetoothDiagnosticError('Connect Device handler failed', error, {
        companionGattConnected: isDeviceConnected(),
      })
      if (error instanceof TrackpadDiscoveryError) {
        setConnectionDiagnostic(error.message)
        setConnectionError('')
      } else if (
        error instanceof DOMException &&
        error.name === 'AbortError'
      ) {
        setConnectionDiagnostic('')
        setConnectionError('')
      } else {
        setConnectionError(
          error instanceof Error
            ? error.message
            : 'Unable to connect to the trackpad.'
        )
      }
    } finally {
      logBluetoothDiagnostic('Connect Device loading state cleared')
      setConnectionAction(null)
    }
  }

  async function handleDisconnect() {
    setConnectionAction('disconnecting')
    setConnectionError('')
    try {
      await disconnectDevice()
    } catch (error) {
      logBluetoothDiagnosticError('Manual GATT disconnect failed', error)
      setConnectionError(
        error instanceof Error
          ? error.message
          : 'Unable to confirm the GATT disconnect.'
      )
    } finally {
      setConnectionAction(null)
    }
  }

  function handlePointerSpeedChange(level: number) {
    if (level === pointerSpeedRef.current) return

    pointerSpeedRef.current = level
    setSettings((previous) => ({
      ...previous,
      pointerSpeed: level,
    }))

    if (!device || !isDeviceConnected()) return

    const sensitivity = pointerSpeedLevelToSensitivity(level)

    setConnectionError('')
    void updateDeviceSensitivity(sensitivity).catch((error: unknown) => {
      if (!isDeviceConnected()) return

      setConnectionError(
        error instanceof Error
          ? `Unable to update sensitivity: ${error.message}`
          : 'Unable to update trackpad sensitivity.'
      )
    })
  }

  function updateActiveGestureProfile(
    update: (profile: GestureProfile) => GestureProfile
  ) {
    setSettings((previous) => ({
      ...previous,
      gestureProfiles: previous.gestureProfiles.map((profile) =>
        profile.id === previous.activeGestureProfileId
          ? update(profile)
          : profile
      ),
    }))
  }

  function selectGestureProfile(id: string) {
    setSettings((previous) => ({
      ...previous,
      activeGestureProfileId: id,
    }))
  }

  function addGestureProfile() {
    setSettings((previous) => {
      const current = previous.gestureProfiles.find(
        (profile) => profile.id === previous.activeGestureProfileId
      )
      const id = `profile-${Date.now()}`
      const next: GestureProfile = current
        ? {
            ...current,
            id,
            name: `${current.name} copy`,
            categories: { ...current.categories },
            mappings: current.mappings.map((mapping) => ({
              ...mapping,
              action: { ...mapping.action },
            })),
          }
        : createDefaultGestureProfile(id, 'Custom profile')
      return {
        ...previous,
        gestureProfiles: [...previous.gestureProfiles, next],
        activeGestureProfileId: id,
      }
    })
  }

  function deleteGestureProfile() {
    setSettings((previous) => {
      if (previous.gestureProfiles.length < 2) return previous
      const remaining = previous.gestureProfiles.filter(
        (profile) => profile.id !== previous.activeGestureProfileId
      )
      return {
        ...previous,
        gestureProfiles: remaining,
        activeGestureProfileId: remaining[0].id,
      }
    })
  }

  function restoreActiveGestureDefaults() {
    updateActiveGestureProfile((profile) =>
      createDefaultGestureProfile(profile.id, profile.name)
    )
  }

  function restoreDefaults() {
    if (DEFAULT_SETTINGS.pointerSpeed !== pointerSpeedRef.current) {
      handlePointerSpeedChange(DEFAULT_SETTINGS.pointerSpeed)
    }

    setSettings({
      ...DEFAULT_SETTINGS,
      gestureProfiles: [createDefaultGestureProfile()],
    })
  }

  function handleSurfaceMove(
    event: React.PointerEvent<HTMLDivElement>
  ) {
    const bounds = event.currentTarget.getBoundingClientRect()

    const x = Math.round(
      ((event.clientX - bounds.left) / bounds.width) * 500
    )

    const y = Math.round(
      ((event.clientY - bounds.top) / bounds.height) * 350
    )

    setCursorPosition({
      x: Math.max(0, Math.min(500, x)),
      y: Math.max(0, Math.min(350, y)),
    })
  }

  const connectedDevice =
    device?.connectionStatus === 'connected' && isDeviceConnected()
      ? device
      : null
  const activeGestureProfile =
    settings.gestureProfiles.find(
      (profile) => profile.id === settings.activeGestureProfileId
    ) ??
    settings.gestureProfiles[0] ??
    DEFAULT_SETTINGS.gestureProfiles[0]
  const primaryGesture = activeGestureProfile.mappings.find(
    (mapping) => mapping.enabled
  )
  const encodedGestureConfiguration = useMemo(
    () =>
      activeGestureProfile
        ? encodeGestureConfiguration(activeGestureProfile)
        : null,
    [activeGestureProfile]
  )
  const gestureConfigurationFingerprint = encodedGestureConfiguration
    ? Array.from(encodedGestureConfiguration).join(',')
    : ''
  const connectedDeviceId = connectedDevice?.id
  const connectedDeviceName = connectedDevice?.name ?? 'Unknown Trackpad'
  const gestureConfigurationSupported =
    connectedDevice?.gestureConfigurationSupported ?? false

  useEffect(() => {
    if (!connectedDeviceId || !encodedGestureConfiguration) {
      syncedGestureConfigurationRef.current = ''
      return
    }

    if (!gestureConfigurationSupported) return

    const configurationKey =
      `${connectedDeviceId}:${gestureConfigurationFingerprint}`
    if (syncedGestureConfigurationRef.current === configurationKey) return

    let active = true
    const timeoutId = setTimeout(() => {
      void updateDeviceGestureConfiguration(encodedGestureConfiguration)
        .then((result) => {
          if (!active) return
          if (result.status === 'unsupported') {
            setConnectionDiagnostic(
              'This firmware does not expose configurable gestures.'
            )
            return
          }
          syncedGestureConfigurationRef.current = configurationKey
          setConnectionDiagnostic('')
        })
        .catch((error: unknown) => {
          if (!active || !isDeviceConnected()) return
          logBluetoothDiagnosticError(
            'Gesture configuration sync failed',
            error,
            { deviceName: connectedDeviceName }
          )
          setConnectionError(
            `Unable to sync gesture settings: ${
              error instanceof Error ? error.message : 'Unknown GATT error.'
            }`
          )
        })
    }, 350)

    return () => {
      active = false
      clearTimeout(timeoutId)
    }
  }, [
    connectedDeviceId,
    connectedDeviceName,
    gestureConfigurationSupported,
    encodedGestureConfiguration,
    gestureConfigurationFingerprint,
  ])

  const chromeGattStatus = connectedDevice
    ? 'Connected'
    : connectionAction === 'reconnecting'
      ? 'Reconnecting...'
      : connectionAction === 'connecting'
        ? 'Connecting...'
        : connectionAction === 'disconnecting'
          ? 'Disconnecting...'
          : 'Disconnected'
  const websiteStatus = connectedDevice
    ? 'Trackpad controls active'
    : connectionAction === 'reconnecting'
      ? 'Restoring the GATT session'
      : connectionAction === 'connecting'
        ? 'Establishing a GATT session'
        : 'Ready to connect'
  const batteryPercentage =
    connectedDevice?.battery.percentage ?? null
  const isConnecting = connectionAction !== null

  useEffect(() => {
    logBluetoothDiagnostic('React UI state committed', {
      companionGatt:
        connectedDevice?.connectionStatus ?? 'disconnected',
      deviceName: connectedDevice?.name,
      connectionAction,
    })
  }, [
    connectedDevice?.connectionStatus,
    connectedDevice?.id,
    connectedDevice?.name,
    connectionAction,
  ])

  return (
    <div className="app">
      <aside className="sidebar">
        <div className="brand">
          <div className="brand-icon">▱</div>

          <div>
            <h2>Touchpad Manager</h2>
            <span>ESP32 HID Suite</span>
          </div>
        </div>

        <nav className="sidebar-nav">
          <button
            className={`nav-item ${
              activePage === 'Dashboard' ? 'active' : ''
            }`}
            onClick={() => setActivePage('Dashboard')}
          >
            <span className="nav-icon">▦</span>
            Dashboard
          </button>

          <button
            className={`nav-item ${
              activePage === 'General Settings' ? 'active' : ''
            }`}
            onClick={() => setActivePage('General Settings')}
          >
            <span className="nav-icon">☷</span>
            General Settings
          </button>

          <button
            className={`nav-item ${
              activePage === 'Gestures' ? 'active' : ''
            }`}
            onClick={() => setActivePage('Gestures')}
          >
            <span className="nav-icon">⌁</span>
            Gestures
          </button>
        </nav>

        <div className="sidebar-device">
          <strong>Wireless Trackpad</strong>
          <span>v0.1.0</span>

          <div className="sidebar-status">
            <span
              className={`status-dot ${
                connectedDevice ? 'connected' : ''
              }`}
            />
            {connectedDevice
              ? 'Companion GATT connected'
              : connectionAction === 'reconnecting'
                ? 'Reconnecting...'
                : connectionAction === 'disconnecting'
                  ? 'Disconnecting...'
                  : 'Companion GATT disconnected'}
          </div>
        </div>
      </aside>

      <main className="main-content">
        <header className="header">
          <div>
            <h1>{activePage}</h1>
            <p>
              {activePage === 'Dashboard'
                ? 'Hardware telemetry, live surface preview, and active configuration.'
                : activePage === 'Gestures'
                  ? 'Customize multi-touch gestures, actions, and hardware-aware profiles.'
                  : 'Configure pointer behavior and device preferences.'}
            </p>
          </div>

          <div className="header-actions">
            <div className="connection-status">
              <span
                className={`status-dot ${
                  connectedDevice ? 'connected' : ''
                }`}
              />
              {connectedDevice
                ? `${connectedDevice.name} · Companion GATT connected`
                : connectionAction === 'reconnecting'
                  ? 'Reconnecting to ESP32...'
                  : connectionAction === 'disconnecting'
                    ? 'Disconnecting from ESP32...'
                    : 'Companion GATT disconnected'}
            </div>

            {connectedDevice ? (
              <button
                className="primary-button disconnect-button"
                onClick={handleDisconnect}
              >
                Disconnect
              </button>
            ) : (
              <button
                className="primary-button"
                onClick={handleConnect}
                disabled={isConnecting}
              >
                <span>ᛒ</span>
                {connectionAction === 'connecting'
                  ? 'Connecting...'
                  : connectionAction === 'disconnecting'
                    ? 'Disconnecting...'
                    : 'Connect Device'}
              </button>
            )}
          </div>
        </header>

        {connectionError && (
          <div className="connection-error" role="alert">
            <span>{connectionError}</span>
            <button onClick={() => setConnectionError('')}>
              Dismiss
            </button>
          </div>
        )}

        {connectionDiagnostic && (
          <p role="status" aria-live="polite">
            {connectionDiagnostic}
          </p>
        )}

        {activePage === 'Dashboard' && (
          <div className="dashboard-content">
            <section className="surface-card panel">
              <div className="panel-heading">
                <div className="panel-title">
                  <h2>ESP32 Precision Trackpad</h2>
                  <span className="hardware-badge">
                    ACTIVE HARDWARE
                  </span>
                </div>

                <span className="protocol-label">HID / BLE</span>
              </div>

              <div
                className="trackpad-surface"
                onPointerMove={handleSurfaceMove}
                onPointerDown={handleSurfaceMove}
              >
                <div className="surface-crosshair">
                  <div className="surface-pointer">⌖</div>

                  <div className="surface-coordinates">
                    <strong>
                      X: {cursorPosition.x} &nbsp; Y: {cursorPosition.y}
                    </strong>
                    <span>Move cursor to test surface preview</span>
                  </div>
                </div>
              </div>

              <div className="surface-footer">
                <div>
                  <span>Trackpad Status</span>
                  <strong>
                    {connectedDevice?.status ?? 'Disconnected'}
                  </strong>
                </div>

                <div>
                  <span>Sensitivity</span>
                  <strong>
                    {connectedDevice
                      ? `${connectedDevice.sensitivity.toFixed(2)}x`
                      : '—'}
                  </strong>
                </div>

                <div>
                  <span>Firmware</span>
                  <strong>v0.1.0-demo</strong>
                </div>
              </div>
            </section>

            <div className="dashboard-right">
              <section className="panel battery-card">
                <div className="panel-heading">
                  <h2>▱ &nbsp; Battery & Power</h2>
                </div>

                <div className="battery-value">
                  <span>{batteryPercentage ?? '—'}</span> %
                </div>

                <div className="battery-bar">
                  <div
                    role="progressbar"
                    aria-label="Firmware-reported battery level"
                    aria-valuemin={0}
                    aria-valuemax={100}
                    aria-valuenow={batteryPercentage ?? undefined}
                    style={{ width: `${batteryPercentage ?? 0}%` }}
                  />
                </div>

                <p>
                  {!connectedDevice
                    ? 'Not connected · Battery level unavailable'
                    : batteryPercentage === null
                      ? `Battery level unavailable${
                          connectedDevice.batteryError
                            ? `: ${connectedDevice.batteryError}`
                            : '.'
                        }`
                      : `Firmware-reported value; not physically measured${
                          connectedDevice.batteryError
                            ? `. ${connectedDevice.batteryError}`
                            : '.'
                        }`}
                </p>
              </section>

              <section className="panel configuration-card">
                <div className="configuration-heading">
                  <h2>⚙ &nbsp; Active Configuration</h2>

                  <button
                    className="text-button"
                    onClick={() => setActivePage('Gestures')}
                  >
                    Edit Gestures →
                  </button>
                </div>

                <div className="configuration-list">
                  <div className="configuration-row">
                    <span>Pointer Speed</span>
                    <span className="value-tag">
                      Level {settings.pointerSpeed}
                    </span>
                  </div>

                  <div className="configuration-row">
                    <span>Tap to Click</span>
                    <span className="value-tag">
                      {activeGestureProfile.tapToClick
                        ? 'Enabled'
                        : 'Disabled'}
                    </span>
                  </div>

                  <div className="configuration-row">
                    <span>Natural Scrolling</span>
                    <span className="value-tag">
                      {activeGestureProfile.naturalScrolling
                        ? 'Enabled'
                        : 'Disabled'}
                    </span>
                  </div>

                  <div className="configuration-row">
                    <span>Gesture Profile</span>
                    <span className="value-tag">
                      {activeGestureProfile.name}
                    </span>
                  </div>

                  <div className="configuration-row">
                    <span>First Active Gesture</span>
                    <span className="value-tag">
                      {primaryGesture
                        ? `${primaryGesture.fingers}F ${GESTURE_TYPE_LABELS[primaryGesture.type]} · ${describeGestureAction(primaryGesture.action)}`
                        : 'None'}
                    </span>
                  </div>
                </div>
              </section>
            </div>
          </div>
        )}

        {activePage === 'General Settings' && (
          <div className="general-settings-content">
            <section className="panel settings-panel">
              <div className="panel-heading">
                <h2>◉ &nbsp; Pointer & Scrolling</h2>
              </div>

              <p className="panel-description">
                Adjust pointer speed, tapping, and scrolling preferences.
              </p>

              <div className="control-group">
                <div className="control-heading">
                  <div>
                    <strong>Pointer Speed</strong>
                    <span>Speed: {settings.pointerSpeed}</span>
                  </div>

                  <span>Level {settings.pointerSpeed}</span>
                </div>

                <input
                  className="range-input"
                  type="range"
                  min="1"
                  max="10"
                  value={settings.pointerSpeed}
                  onChange={(event) =>
                    handlePointerSpeedChange(Number(event.target.value))
                  }
                />

                <div className="range-labels">
                  {Array.from({ length: 10 }, (_, index) => (
                    <span key={index}>{index + 1}</span>
                  ))}
                </div>

                <p className="panel-description">
                  {connectedDevice
                    ? `ESP32 sensitivity: ${connectedDevice.sensitivity.toFixed(2)} (0.5–3.0)`
                    : 'Changes are saved locally and sync when connected.'}
                </p>
              </div>

              <div className="toggle-control">
                <div>
                  <strong>Tap to Click</strong>
                  <span>Tap the touchpad surface to register a click.</span>
                </div>

                <label className="switch">
                  <input
                    type="checkbox"
                    checked={activeGestureProfile.tapToClick}
                    onChange={(event) =>
                      updateActiveGestureProfile((profile) => ({
                        ...profile,
                        tapToClick: event.target.checked,
                      }))
                    }
                  />
                  <span className="switch-slider" />
                </label>
              </div>

              <div className="toggle-control">
                <div>
                  <strong>Natural Scrolling</strong>
                  <span>Reverse scrolling direction to match touch content.</span>
                </div>

                <label className="switch">
                  <input
                    type="checkbox"
                    checked={activeGestureProfile.naturalScrolling}
                    onChange={(event) =>
                      updateActiveGestureProfile((profile) => ({
                        ...profile,
                        naturalScrolling: event.target.checked,
                      }))
                    }
                  />
                  <span className="switch-slider" />
                </label>
              </div>
            </section>

            <section className="panel device-settings-panel">
              <div>
                <h2>▣ &nbsp; Device & System</h2>
                <p className="panel-description">
                  Hardware status and application defaults.
                </p>
              </div>

              <div className="device-information">
                <div>
                  <span>Device</span>
                  <strong>
                    {connectedDevice?.name ?? 'Wireless Trackpad (Demo)'}
                  </strong>
                </div>

                <div>
                  <span>Windows HID</span>
                  <strong>Independent; status unavailable to this website</strong>
                </div>

                <div>
                  <span>Chrome GATT</span>
                  <strong>{chromeGattStatus}</strong>
                </div>

                <div>
                  <span>Website</span>
                  <strong>{websiteStatus}</strong>
                </div>

                <div>
                  <span>Battery</span>
                  <strong>
                    {batteryPercentage === null
                      ? 'Unavailable'
                      : `${batteryPercentage}% · firmware-reported`}
                  </strong>
                </div>

                <button
                  className="secondary-button"
                  onClick={restoreDefaults}
                >
                  Restore Defaults
                </button>
              </div>
            </section>
          </div>
        )}

        {activePage === 'Gestures' && (
          <GestureSettings
            profiles={settings.gestureProfiles}
            profile={activeGestureProfile}
            capabilities={connectedDevice?.gestureCapabilities ?? null}
            capabilitiesError={
              connectedDevice?.gestureCapabilitiesError ?? null
            }
            connected={connectedDevice !== null}
            configurationSupported={
              connectedDevice?.gestureConfigurationSupported ?? false
            }
            onSelectProfile={selectGestureProfile}
            onProfileChange={(nextProfile) =>
              updateActiveGestureProfile(() => nextProfile)
            }
            onAddProfile={addGestureProfile}
            onDeleteProfile={deleteGestureProfile}
            onRestoreDefaults={restoreActiveGestureDefaults}
          />
        )}

        <footer className="app-footer">
          Gesture profiles and pointer sensitivity are saved in this browser.
          Gesture profiles sync over the companion GATT connection when
          supported firmware is connected. Build 0.1.0
        </footer>
      </main>
    </div>
  )
}

export default App
