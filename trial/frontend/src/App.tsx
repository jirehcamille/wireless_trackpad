
import { useEffect, useRef, useState } from 'react'
import './App.css'
import './Studio.css'

import {
  DEFAULT_SETTINGS,
  createDefaultGestureProfile,
  loadSettings,
  saveSettings,
} from './services/settings'
import {
  encodeGestureConfiguration,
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
  readDeviceGestureConfiguration,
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

type Page =
  | 'Overview'
  | 'Point & Click'
  | 'Scroll & Zoom'
  | 'Gestures'
  | 'Settings'
  | 'Help & About'
type Theme = 'Light' | 'Dark'
type NavIconName =
  | 'overview'
  | 'pointer'
  | 'scroll'
  | 'gestures'
  | 'settings'
  | 'help'
type IconName =
  | 'overview'
  | 'pointer'
  | 'scroll'
  | 'gestures'
  | 'settings'
  | 'help'
  | 'bluetooth'

interface AppPreferences {
  theme: Theme
  autoReconnect: boolean
  showConnectionNotifications: boolean
  showConfigurationNotifications: boolean
}

const APP_PREFERENCES_KEY = 'wireless-trackpad-app-preferences'
const DEFAULT_APP_PREFERENCES: AppPreferences = {
  theme: 'Light',
  autoReconnect: true,
  showConnectionNotifications: true,
  showConfigurationNotifications: true,
}

const ICON_PATHS: Record<IconName, string> = {
  overview: 'M3 10.5 12 3l9 7.5M5 9v11h14V9M9 20v-6h6v6',
  pointer: 'm5 3 14 12-6 .5-3 5.5L5 3Z',
  scroll: 'M12 3v18m-6-6 6 6 6-6M6 9l6-6 6 6',
  gestures: 'M8 11V5a1.5 1.5 0 0 1 3 0v5-7a1.5 1.5 0 0 1 3 0v7-5a1.5 1.5 0 0 1 3 0v7-3a1.5 1.5 0 0 1 3 0v6c0 5-3 8-8 8h-1c-2 0-3-1-4-2l-4-5a1.5 1.5 0 0 1 2-2l3 2',
  settings: 'M12 8a4 4 0 1 0 0 8 4 4 0 0 0 0-8Zm0-5v2m0 14v2m9-9h-2M5 12H3m15.36-6.36-1.42 1.42M7.06 16.94l-1.42 1.42m12.72 0-1.42-1.42M7.06 7.06 5.64 5.64',
  help: 'M12 22a10 10 0 1 0 0-20 10 10 0 0 0 0 20Zm-3-13a3 3 0 1 1 5 2c-1.2 1-2 1.4-2 3m0 4h.01',
  bluetooth: 'm7 7 10 10-5 5V2l5 5L7 17',
}


function Icon({ name }: { name: IconName }) {
  return (
    <svg
      aria-hidden="true"
      viewBox="0 0 24 24"
      fill="none"
      stroke="currentColor"
      strokeLinecap="round"
      strokeLinejoin="round"
      strokeWidth="1.8"
    >
      <path d={ICON_PATHS[name]} />
    </svg>
  )
}

function NavButton({
  page,
  activePage,
  onSelect,
  icon,
}: {
  page: Page
  activePage: Page
  onSelect: (page: Page) => void
  icon: NavIconName
}) {
  return (
    <button
      className={`nav-item ${activePage === page ? 'active' : ''}`}
      onClick={() => onSelect(page)}
      aria-current={activePage === page ? 'page' : undefined}
    >
      <span className="nav-icon">
        <Icon name={icon} />
      </span>
      {page}
    </button>
  )
}

function PreferenceToggle({
  title,
  description,
  checked,
  onChange,
}: {
  title: string
  description?: string
  checked: boolean
  onChange: (checked: boolean) => void
}) {
  return (
    <div className="toggle-control">
      <div>
        <strong>{title}</strong>
        {description && <span>{description}</span>}
      </div>
      <label className="switch">
        <input
          aria-label={title}
          type="checkbox"
          checked={checked}
          onChange={(event) => onChange(event.target.checked)}
        />
        <span className="switch-slider" />
      </label>
    </div>
  )
}

function BatteryStatus({
  percentage,
  charging,
  connected,
  error,
  compact = false,
}: {
  percentage: number | null
  charging: boolean | null
  connected: boolean
  error?: string | null
  compact?: boolean
}) {
  const value = connected
    ? percentage === null
      ? 'Unavailable'
      : `${percentage}%`
    : compact
      ? '—'
      : 'Unavailable'
  const warning = connected && percentage !== null
    ? percentage <= 10 ? 'Critical battery' : percentage <= 20 ? 'Low battery' : ''
    : ''
  const levelClass = warning === 'Critical battery' ? 'battery-low battery-critical' : warning ? 'battery-low' : ''
  const chargeStatus = !connected
    ? 'Connect to read battery status'
    : charging === true
      ? 'Charging'
      : charging === false
        ? 'Not charging'
        : 'Charging status unavailable'

  return (
    <div
      className={`battery-status ${compact ? 'compact' : ''} ${levelClass}`}
      role="group"
      aria-label={`Battery status: ${value}${warning ? `, ${warning}` : ''} `}
    >
      <svg aria-hidden="true" viewBox="0 0 24 24" fill="none">
        <rect x="3" y="7" width="17" height="10" rx="2" />
        <path d="M22 10v4" />
        {charging && <path d="M12 8.5 9.5 12h2l-.5 3.5 3-4h-2l.5-3Z" />}
      </svg>
      <div className="battery-status-copy">
        <strong>{value}</strong>
        {warning && <span role="status" className="battery-warning">{warning}</span>}
        {!compact && <span>{chargeStatus}</span>}
      </div>
      {!compact && percentage !== null && (
        <div
          className="battery-meter"
          role="progressbar"
          aria-label="Battery level"
          aria-valuemin={0}
          aria-valuemax={100}
          aria-valuenow={percentage}
        >
          <span style={{ width: `${percentage}%` }} />
        </div>
      )}
      {!compact && error && <small>{error}</small>}
    </div>
  )
}

function loadAppPreferences(): AppPreferences {
  try {
    const saved = localStorage.getItem(APP_PREFERENCES_KEY)
    if (!saved) return DEFAULT_APP_PREFERENCES

    const value: unknown = JSON.parse(saved)
    if (typeof value !== 'object' || value === null) {
      return DEFAULT_APP_PREFERENCES
    }

    const preferences = value as Partial<AppPreferences>
    return {
      theme: preferences.theme === 'Dark' ? 'Dark' : 'Light',
      autoReconnect:
        typeof preferences.autoReconnect === 'boolean'
          ? preferences.autoReconnect
          : DEFAULT_APP_PREFERENCES.autoReconnect,
      showConnectionNotifications:
        typeof preferences.showConnectionNotifications === 'boolean'
          ? preferences.showConnectionNotifications
          : DEFAULT_APP_PREFERENCES.showConnectionNotifications,
      showConfigurationNotifications:
        typeof preferences.showConfigurationNotifications === 'boolean'
          ? preferences.showConfigurationNotifications
          : DEFAULT_APP_PREFERENCES.showConfigurationNotifications,
    }
  } catch {
    return DEFAULT_APP_PREFERENCES
  }
}

type ConnectionAction =
  | 'connecting'
  | 'reconnecting'
  | 'disconnecting'
  | null

function App() {
  const [activePage, setActivePage] = useState<Page>('Overview')

  const [settings, setSettings] =
    useState<TrackpadSettings>(loadSettings)
  const [appPreferences, setAppPreferences] =
    useState<AppPreferences>(loadAppPreferences)
  const pointerSpeedRef = useRef(settings.pointerSpeed)
  const autoReconnectRef = useRef(appPreferences.autoReconnect)
  const appPreferencesRef = useRef(appPreferences)
  const wasConnectedRef = useRef(false)
  const automaticReconnectAttemptedRef = useRef(false)
  const automaticReconnectPendingRef = useRef(false)

  const [configurationReady, setConfigurationReady] = useState(false)
  const [device, setDevice] = useState<TrackpadDevice | null>(null)
  const [connectionAction, setConnectionAction] =
    useState<ConnectionAction>('reconnecting')
  const [connectionDiagnostic, setConnectionDiagnostic] = useState('')
  const [connectionError, setConnectionError] = useState('')

  function updateAppPreferences(
    update: (previous: AppPreferences) => AppPreferences
  ) {
    const next = update(appPreferencesRef.current)
    try {
      localStorage.setItem(APP_PREFERENCES_KEY, JSON.stringify(next))
    } catch (error) {
      setConnectionError(
        `Unable to save application preferences: ${
          error instanceof Error ? error.message : 'Storage is unavailable.'
        }`
      )
      return
    }

    appPreferencesRef.current = next
    autoReconnectRef.current = next.autoReconnect
    setAppPreferences(next)
  }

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
            setConfigurationReady(false)
            void readDeviceGestureConfiguration().then(profile => {
              if (!active || !isDeviceConnected()) return
              setSettings(previous => ({ ...previous, gestureProfiles: [...previous.gestureProfiles.filter(p => p.id !== profile.id), profile], activeGestureProfileId: profile.id }))
              setConfigurationReady(true)
            }).catch(error => {
              if (active) setConnectionError(`Configuration readback failed: ${String(error)}`)
            })
            pointerSpeedRef.current = pointerSpeed
            setSettings((previous) =>
              previous.pointerSpeed === pointerSpeed
                ? previous
                : { ...previous, pointerSpeed }
            )
          }
          wasConnectedRef.current = true
        } else if (wasConnectedRef.current) {
          setConfigurationReady(false)
          wasConnectedRef.current = false
          if (disconnectReason === 'unexpected') {
            if (!autoReconnectRef.current) {
              setConnectionDiagnostic(
                'Automatic reconnect is off. Use Connect Device to reconnect.'
              )
              return
            }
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

    if (!autoReconnectRef.current) {
      setConnectionAction(null)
      return () => {
        active = false
      }
    }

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

  function restoreAppDefaults() {
    restoreDefaults()
    updateAppPreferences(() => DEFAULT_APP_PREFERENCES)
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
  const [applyingProfile, setApplyingProfile] = useState(false)
  const [saveFeedback, setSaveFeedback] = useState('')

  async function applyGestureProfile() {
    if (!isDeviceConnected() || applyingProfile || !configurationReady) return
    setApplyingProfile(true)
    setSaveFeedback('Saving changes…')
    setConnectionError('')
    setConnectionDiagnostic('')
    try {
      const result = await updateDeviceGestureConfiguration(
        encodeGestureConfiguration(activeGestureProfile)
      )
      setSaveFeedback(result.status === 'written'
        ? 'Changes saved to your trackpad.'
        : 'Firmware does not support gesture configuration.')
    } catch (error) {
      setSaveFeedback(error instanceof Error ? `Save failed: ${error.message}` : 'Unable to save changes to your trackpad.')
    } finally {
      setApplyingProfile(false)
    }
  }

  const chromeGattStatus = connectedDevice
    ? 'Connected'
    : connectionAction === 'reconnecting'
      ? 'Reconnecting...'
      : connectionAction === 'connecting'
        ? 'Connecting...'
        : connectionAction === 'disconnecting'
          ? 'Disconnecting...'
          : 'Disconnected'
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
    <div className={`app theme-${appPreferences.theme.toLowerCase()}`}>
      <aside className="sidebar">
        <div className="brand">
          <div className="brand-icon">
            <Icon name="gestures" />
          </div>
          <h2>Trackpad Studio</h2>
        </div>

        <nav className="sidebar-nav">
          <div className="nav-group">
            <span className="nav-label">DEVICE</span>
            <NavButton
              page="Overview"
              activePage={activePage}
              onSelect={setActivePage}
              icon="overview"
            />
          </div>
          <div className="nav-group">
            <span className="nav-label">CUSTOMIZATION</span>
            <NavButton
              page="Point & Click"
              activePage={activePage}
              onSelect={setActivePage}
              icon="pointer"
            />
            <NavButton
              page="Scroll & Zoom"
              activePage={activePage}
              onSelect={setActivePage}
              icon="scroll"
            />
            <NavButton
              page="Gestures"
              activePage={activePage}
              onSelect={setActivePage}
              icon="gestures"
            />
          </div>
          <div className="nav-group">
            <span className="nav-label">PREFERENCES</span>
            <NavButton
              page="Settings"
              activePage={activePage}
              onSelect={setActivePage}
              icon="settings"
            />
            <NavButton
              page="Help & About"
              activePage={activePage}
              onSelect={setActivePage}
              icon="help"
            />
          </div>
        </nav>

        <div className="sidebar-device">
          <Icon name="bluetooth" />
          <div className="sidebar-device-info">
            <strong>{connectedDevice?.name ?? 'Trackpad Device'}</strong>
            <span className="sidebar-status">
              <span className={`status-dot ${connectedDevice ? 'connected' : ''}`} />
              {connectedDevice ? 'Connected' : chromeGattStatus}
            </span>
          </div>
          <div className="sidebar-battery">
            <span>Battery</span>
            <BatteryStatus
              percentage={batteryPercentage}
              charging={connectedDevice?.battery.charging ?? null}
              connected={connectedDevice !== null}
              compact
            />
          </div>
          <span className="app-version">v1.0.0</span>
        </div>
      </aside>

      <main className="main-content">
        <header className="header">
          <div>
            <h1>{activePage}</h1>
            <p>
              {activePage === 'Overview'
                ? 'Manage your trackpad connection and device information.'
                : activePage === 'Point & Click'
                  ? 'Adjust pointer sensitivity and tap behavior.'
                  : activePage === 'Scroll & Zoom'
                    ? 'Configure scrolling behavior and zoom gestures.'
                    : activePage === 'Gestures'
                      ? 'Assign actions to supported trackpad gestures.'
                      : activePage === 'Settings'
                        ? 'Application and device preferences'
                        : 'Setup instructions, troubleshooting, and application information.'}
            </p>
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

        {connectionDiagnostic && appPreferences.showConnectionNotifications && (
          <p className="connection-diagnostic" role="status" aria-live="polite">
            {connectionDiagnostic}
          </p>
        )}

        {activePage === 'Overview' && (
          <div className="overview-page">
            <section className="panel overview-device-card">
              <div className="overview-device-main">
                <div className="overview-card-heading">
                  <h2>Trackpad Device</h2>
                  <span
                    className={`status-chip ${
                      connectedDevice ? 'is-connected' : ''
                    }`}
                  >
                    <span className={`status-dot ${connectedDevice ? 'connected' : ''}`} />
                    {connectedDevice ? 'Connected' : chromeGattStatus}
                  </span>
                </div>

                <div className="device-status-list">
                  <div className="device-status-row">
                    <span><Icon name="overview" /> Windows mouse (HID)</span>
                    <strong className="muted-status">Status unavailable to this app</strong>
                  </div>
                  <div className="device-status-row">
                    <span>Connection Type</span>
                    <strong>{connectedDevice ? 'Bluetooth LE' : '—'}</strong>
                  </div>
                  <div className="device-status-row">
                    <span>Battery</span>
                    <BatteryStatus
                      percentage={batteryPercentage}
                      charging={connectedDevice?.battery.charging ?? null}
                      connected={connectedDevice !== null}
                      error={connectedDevice?.batteryError}
                    />
                  </div>
                  <div className="device-status-row">
                    <span>Maximum Touch Points</span>
                    <strong>
                      {connectedDevice?.gestureCapabilities?.driverMaximumPoints ?? '—'}
                    </strong>
                  </div>
                </div>
              </div>
              <div className="overview-connect-action">
                <button
                  className={`primary-button ${connectedDevice ? 'disconnect-button' : ''}`}
                  onClick={connectedDevice ? handleDisconnect : handleConnect}
                  disabled={isConnecting}
                >
                  <Icon name="bluetooth" />
                  {connectionAction === 'connecting'
                    ? 'Connecting…'
                    : connectionAction === 'reconnecting'
                      ? 'Reconnecting…'
                      : connectionAction === 'disconnecting'
                        ? 'Disconnecting…'
                        : connectedDevice
                          ? 'Disconnect'
                          : 'Connect Device'}
                </button>
              </div>
            </section>

          </div>
        )}

        {activePage === 'Point & Click' && (
          <div className="feature-page">
            <section className="panel feature-card">
              <div className="feature-heading">
                <Icon name="pointer" />
                <div>
                  <h2>Touch Sensitivity</h2>
                  <p>Adjust how responsive the trackpad is to your touch.</p>
                </div>
              </div>
              <div className="sensitivity-control">
                <input
                  aria-label="Touch sensitivity"
                  type="range"
                  min="1"
                  max="10"
                  value={settings.pointerSpeed}
                  onChange={(event) =>
                    handlePointerSpeedChange(Number(event.target.value))
                  }
                />
                <output>{settings.pointerSpeed * 10}</output>
              </div>
              <p className="control-hint">
                {connectedDevice
                  ? `Device sensitivity: ${connectedDevice.sensitivity.toFixed(2)}x`
                  : 'Connect the device to apply sensitivity changes.'}
              </p>
            </section>

            <section className="panel feature-card">
              <PreferenceToggle
                title="Tap to Click"
                description="Tap the touch surface to perform a left click."
                checked={activeGestureProfile.tapToClick}
                onChange={(checked) =>
                  updateActiveGestureProfile((profile) => ({
                    ...profile,
                    tapToClick: checked,
                  }))
                }
              />
            </section>
          </div>
        )}

        {activePage === 'Scroll & Zoom' && (
          <div className="feature-page">
            <section className="panel feature-card">
              <div className="feature-heading">
                <Icon name="scroll" />
                <div>
                  <h2>Scrolling</h2>
                </div>
              </div>
              <PreferenceToggle
                title="Enable Scrolling"
                checked={activeGestureProfile.scrollingEnabled}
                onChange={(checked) =>
                  updateActiveGestureProfile((profile) => ({
                    ...profile,
                    scrollingEnabled: checked,
                  }))
                }
              />
              <PreferenceToggle
                title="Natural Scrolling"
                description="Scroll in the same direction as your finger movement."
                checked={activeGestureProfile.naturalScrolling}
                onChange={(checked) =>
                  updateActiveGestureProfile((profile) => ({
                    ...profile,
                    naturalScrolling: checked,
                  }))
                }
              />
            </section>

            <section className="panel feature-card">
              <div className="feature-heading">
                <Icon name="pointer" />
                <div>
                  <h2>Zoom</h2>
                  <p>Use pinch gestures to zoom in or out.</p>
                </div>
              </div>
              <PreferenceToggle
                title="Enable Zoom"
                checked={activeGestureProfile.categories.pinches}
                onChange={(checked) =>
                  updateActiveGestureProfile((profile) => ({
                    ...profile,
                    categories: { ...profile.categories, pinches: checked },
                  }))
                }
              />
            </section>
          </div>
        )}

        {(activePage === 'Point & Click' ||
          activePage === 'Scroll & Zoom' ||
          activePage === 'Gestures') && (
          <div className="page-actions">
            <div>
              {appPreferences.showConfigurationNotifications && (
                <p role="status" aria-live="polite">{saveFeedback}</p>
              )}
              <span>{configurationReady ? 'Gesture profile ready to apply.' : connectedDevice ? 'Waiting for device configuration.' : ''}</span>
              {!connectedDevice && (
                <span>Changes are saved in this browser. Connect to transfer supported settings.</span>
              )}
            </div>
            <button
              className="primary-button save-button"
              disabled={
                !connectedDevice?.gestureConfigurationSupported ||
                applyingProfile ||
                !configurationReady
              }
              onClick={applyGestureProfile}
            >
              {applyingProfile ? 'Saving…' : 'Apply gesture settings'}
            </button>
          </div>
        )}

        {activePage === 'Settings' && (
          <div className="settings-page">
            <section className="panel settings-card">
              <div className="feature-heading">
                <Icon name="settings" />
                <div>
                  <h2>Appearance</h2>
                </div>
              </div>
              <label className="select-control">
                <span>Theme</span>
                <select
                  value={appPreferences.theme}
                  onChange={(event) =>
                    updateAppPreferences((previous) => ({
                      ...previous,
                      theme: event.target.value === 'Dark' ? 'Dark' : 'Light',
                    }))
                  }
                >
                  <option value="Light">Light</option>
                  <option value="Dark">Dark</option>
                </select>
              </label>
            </section>

            <section className="panel settings-card">
              <div className="feature-heading">
                <Icon name="bluetooth" />
                <div>
                  <h2>Connectivity</h2>
                </div>
              </div>
              <PreferenceToggle
                title="Auto Reconnect"
                description="Reconnect to a previously authorized trackpad at startup and after an unexpected disconnect."
                checked={appPreferences.autoReconnect}
                onChange={(checked) =>
                  updateAppPreferences((previous) => ({
                    ...previous,
                    autoReconnect: checked,
                  }))
                }
              />
              <p className="control-hint">Connection timing is managed by Windows and the browser.</p>
            </section>

            <section className="panel settings-card">
              <div className="feature-heading">
                <Icon name="help" />
                <div>
                  <h2>Notifications</h2>
                </div>
              </div>
              <PreferenceToggle
                title="Show Connection Notifications"
                checked={appPreferences.showConnectionNotifications}
                onChange={(checked) =>
                  updateAppPreferences((previous) => ({
                    ...previous,
                    showConnectionNotifications: checked,
                  }))
                }
              />
              <PreferenceToggle
                title="Show Configuration Notifications"
                checked={appPreferences.showConfigurationNotifications}
                onChange={(checked) =>
                  updateAppPreferences((previous) => ({
                    ...previous,
                    showConfigurationNotifications: checked,
                  }))
                }
              />
            </section>

            <section className="panel restore-card">
              <div>
                <h2>Restore Defaults</h2>
                <p>Reset app preferences and gesture configurations to their defaults.</p>
              </div>
              <button className="secondary-button" onClick={() => { if (window.confirm('Reset application preferences and gesture profiles?')) restoreAppDefaults() }}>
                Restore Defaults
              </button>
            </section>
          </div>
        )}

        {activePage === 'Help & About' && (
          <div className="help-page">
            <div className="help-lower-grid">
              <section className="panel faq-card">
                <h2>User guide & troubleshooting</h2>
                <details open>
                  <summary>How do I connect my trackpad?</summary>
                  <p>Turn on the trackpad and open Trackpad Studio. Previously authorized devices reconnect automatically when available and automatic reconnect is enabled. If the trackpad is disconnected or connecting for the first time, select Connect Device in Overview, choose your trackpad if prompted, and approve Bluetooth access. Follow any system pairing prompt that appears.</p>
                </details>
                <details>
                  <summary>How do I configure gestures?</summary>
                  <p>Check that gesture recognition is enabled, then save the profile while the trackpad is connected. Some firmware versions do not support gesture configuration.</p>
                </details>
                <details>
                  <summary>How do I change touch sensitivity?</summary>
                  <p>Open Point & Click and move the sensitivity slider. When connected, the device is updated as you adjust it.</p>
                </details>
                <details>
                  <summary>How do I configure scrolling and zoom?</summary>
                  <p>Open Scroll &amp; Zoom to edit scrolling direction and pinch recognition. Select Apply gesture settings while connected to transfer the profile.</p>
                </details>
                <details>
                  <summary>Why is battery status unavailable?</summary>
                  <p>Connect the app to read battery data. The installed firmware must expose a battery reading.</p>
                </details>
                <details>
                  <summary>Can I use the trackpad without this app?</summary>
                  <p>Yes. Once paired, basic mouse input can work without Trackpad Studio. The app reconnects to authorized devices for configuration and device status; Windows mouse input is managed by the operating system.</p>
                </details>
              </section>

              <section className="panel about-card">
                <h2>About</h2>
                <div className="about-brand">
                  <span className="about-logo">
                    <Icon name="gestures" />
                  </span>
                  <span><strong>Trackpad Studio</strong><small>v1.0.0</small></span>
                </div>
                <details>
                  <summary>Application Information</summary>
                  <p>Trackpad Studio configures a compatible trackpad through the browser's Bluetooth interface.</p>
                </details>
                <details>
                  <summary>Supported Gestures</summary>
                  <p>Available gesture mappings depend on the installed firmware and reported capabilities.</p>
                </details>
                <details>
                  <summary>Known Limitations</summary>
                  <p>Windows HID status and physical button customization are not exposed by the current web interface.</p>
                </details>
              </section>
            </div>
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
          Trackpad Studio · Build 0.1.0
        </footer>
      </main>
    </div>
  )
}

export default App
