
import { useEffect, useState } from 'react'
import './App.css'

import {
  DEFAULT_SETTINGS,
  loadSettings,
  saveSettings,
} from './services/settings'

import {
  connectDevice,
  disconnectDevice,
  getConnectedDevice,
} from './services/deviceManager'

import type {
  TrackpadSettings,
  TrackpadDevice,
} from './types/device'

type Page = 'Dashboard' | 'General Settings'

function App() {
  const [activePage, setActivePage] = useState<Page>('Dashboard')

  const [settings, setSettings] =
    useState<TrackpadSettings>(loadSettings)

  const [device, setDevice] = useState<TrackpadDevice | null>(null)
  const [isConnecting, setIsConnecting] = useState(false)
  const [connectionError, setConnectionError] = useState('')

  const [cursorPosition, setCursorPosition] = useState({
    x: 342,
    y: 218,
  })

  useEffect(() => {
    saveSettings(settings)
  }, [settings])

  async function handleConnect() {
    setIsConnecting(true)
    setConnectionError('')

    try {
      const connected = await connectDevice()
      setDevice(connected)

      const bluetoothDevice = getConnectedDevice()

      bluetoothDevice?.addEventListener(
        'gattserverdisconnected',
        () => {
          setDevice(null)
        },
        { once: true }
      )
    } catch (error) {
      // Canceling the Bluetooth picker is not treated as an error.
      if (
        error instanceof DOMException &&
        error.name === 'NotFoundError'
      ) {
        setConnectionError('')
      } else {
        setConnectionError(
          error instanceof Error
            ? error.message
            : 'Unable to connect to the trackpad.'
        )
      }
    } finally {
      setIsConnecting(false)
    }
  }

  function handleDisconnect() {
    disconnectDevice()
    setDevice(null)
    setConnectionError('')
  }

  function restoreDefaults() {
    setSettings({ ...DEFAULT_SETTINGS })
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
        </nav>

        <div className="sidebar-device">
          <strong>Wireless Trackpad</strong>
          <span>v0.1.0</span>

          <div className="sidebar-status">
            <span className={`status-dot ${device ? 'connected' : ''}`} />
            {device ? 'Connected' : 'Not Connected · Demo Mode'}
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
                : 'Configure pointer behavior, multi-touch gestures, and device preferences.'}
            </p>
          </div>

          <div className="header-actions">
            <div className="connection-status">
              <span className={`status-dot ${device ? 'connected' : ''}`} />
              {device ? 'ESP32 Connected' : 'ESP32 Not Connected'}
            </div>

            {device ? (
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
                {isConnecting ? 'Connecting...' : 'Connect Device'}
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
                  <span>Protocol</span>
                  <strong>Bluetooth LE / USB</strong>
                </div>

                <div>
                  <span>Sync State</span>
                  <strong>Local Storage</strong>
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
                  <span>—</span> %
                </div>

                <div className="battery-bar">
                  <div />
                </div>

                <p>
                  {device
                    ? 'Connected · Waiting for battery GATT data'
                    : 'Device not connected · Connect ESP32 to view battery level'}
                </p>
              </section>

              <section className="panel configuration-card">
                <div className="configuration-heading">
                  <h2>⚙ &nbsp; Active Configuration</h2>

                  <button
                    className="text-button"
                    onClick={() => setActivePage('General Settings')}
                  >
                    Edit in Settings →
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
                      {settings.tapToClick ? 'Enabled' : 'Disabled'}
                    </span>
                  </div>

                  <div className="configuration-row">
                    <span>Natural Scrolling</span>
                    <span className="value-tag">
                      {settings.naturalScrolling ? 'Enabled' : 'Disabled'}
                    </span>
                  </div>

                  <div className="configuration-row">
                    <span>3-Finger Gesture</span>
                    <span className="value-tag">
                      {settings.threeFingerGesture}
                    </span>
                  </div>

                  <div className="configuration-row">
                    <span>4-Finger Gesture</span>
                    <span className="value-tag">
                      {settings.fourFingerGesture}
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
                    setSettings((prev) => ({
                      ...prev,
                      pointerSpeed: Number(event.target.value),
                    }))
                  }
                />

                <div className="range-labels">
                  {Array.from({ length: 10 }, (_, index) => (
                    <span key={index}>{index + 1}</span>
                  ))}
                </div>
              </div>

              <div className="toggle-control">
                <div>
                  <strong>Tap to Click</strong>
                  <span>Tap the touchpad surface to register a click.</span>
                </div>

                <label className="switch">
                  <input
                    type="checkbox"
                    checked={settings.tapToClick}
                    onChange={(event) =>
                      setSettings((prev) => ({
                        ...prev,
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
                    checked={settings.naturalScrolling}
                    onChange={(event) =>
                      setSettings((prev) => ({
                        ...prev,
                        naturalScrolling: event.target.checked,
                      }))
                    }
                  />
                  <span className="switch-slider" />
                </label>
              </div>
            </section>

            <section className="panel settings-panel">
              <div className="panel-heading">
                <h2>♧ &nbsp; Multi-Touch Gestures</h2>
              </div>

              <p className="panel-description">
                Configure three and four-finger system actions.
              </p>

              <div className="gesture-control">
                <label htmlFor="three-finger">
                  Three-Finger Gesture
                </label>

                <select
                  id="three-finger"
                  value={settings.threeFingerGesture}
                  onChange={(event) =>
                    setSettings((prev) => ({
                      ...prev,
                      threeFingerGesture: event.target.value,
                    }))
                  }
                >
                  <option>Task View</option>
                  <option>Switch apps</option>
                  <option>Nothing</option>
                </select>
              </div>

              <div className="gesture-control">
                <label htmlFor="four-finger">
                  Four-Finger Gesture
                </label>

                <select
                  id="four-finger"
                  value={settings.fourFingerGesture}
                  onChange={(event) =>
                    setSettings((prev) => ({
                      ...prev,
                      fourFingerGesture: event.target.value,
                    }))
                  }
                >
                  <option>Switch desktops</option>
                  <option>Task View</option>
                  <option>Nothing</option>
                </select>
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
                    {device?.name ?? 'Wireless Trackpad (Demo)'}
                  </strong>
                </div>

                <div>
                  <span>Connection</span>
                  <strong>{device ? 'Connected' : 'Not connected'}</strong>
                </div>

                <div>
                  <span>Battery</span>
                  <strong>Unavailable</strong>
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

        <footer className="app-footer">
          Demo interface — settings are stored locally until synced with
          Windows or ESP32 hardware. Build 0.1.0
        </footer>
      </main>
    </div>
  )
}

export default App
