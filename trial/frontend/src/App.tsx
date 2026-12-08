
import { useEffect, useState } from 'react'
import './App.css'

import {
  DEFAULT_SETTINGS,
  loadSettings,
  saveSettings,
} from './services/settings'

import type { TrackpadSettings } from './types/device'

type Page =
  | 'Dashboard'
  | 'Pointer Settings'
  | 'Gesture Settings'
  | 'Device Settings'

function App() {
  const [activePage, setActivePage] = useState<Page>('Dashboard')

  const [settings, setSettings] =
    useState<TrackpadSettings>(loadSettings)

  // Automatically save settings whenever they change
  useEffect(() => {
    saveSettings(settings)
  }, [settings])

  const pages: Page[] = [
    'Dashboard',
    'Pointer Settings',
    'Gesture Settings',
    'Device Settings',
  ]

  function restoreDefaults() {
    setSettings({ ...DEFAULT_SETTINGS })
  }

  return (
    <div className="app">
      <aside className="sidebar">
        <h2>Touchpad Manager</h2>

        <nav>
          {pages.map((page) => (
            <button
              key={page}
              className={`nav-item ${
                activePage === page ? 'active' : ''
              }`}
              onClick={() => setActivePage(page)}
            >
              {page}
            </button>
          ))}
        </nav>

        <div className="sidebar-footer">
          Wireless Trackpad
          <br />
          Version 0.1.0
        </div>
      </aside>

      <main className="main-content">
        <header className="header">
          <div>
            <h1>{activePage}</h1>
            <p>Manage your wireless trackpad.</p>
          </div>

          <span className="status">Not Connected</span>
        </header>

        {activePage === 'Dashboard' && (
          <>
            <section className="device-card">
              <div>
                <p className="eyebrow">CURRENT DEVICE</p>
                <h2>Wireless Trackpad</h2>
                <p>ESP32-S3 · BLE connection pending</p>
              </div>

              <div className="device-icon">⌖</div>
            </section>

            <section className="settings-grid">
              <div className="setting-card">
                <h3>Pointer Settings</h3>
                <p>Adjust pointer speed, tapping, and scrolling.</p>
                <button onClick={() => setActivePage('Pointer Settings')}>
                  View Settings →
                </button>
              </div>

              <div className="setting-card">
                <h3>Gesture Settings</h3>
                <p>Configure three-finger and four-finger gestures.</p>
                <button onClick={() => setActivePage('Gesture Settings')}>
                  View Gestures →
                </button>
              </div>

              <div className="setting-card">
                <h3>Battery</h3>
                <p>Battery information from the ESP32-S3.</p>
                <span className="muted">Waiting for device</span>
              </div>

              <div className="setting-card">
                <h3>Device Settings</h3>
                <p>View device information and preferences.</p>
                <button onClick={() => setActivePage('Device Settings')}>
                  View Settings →
                </button>
              </div>
            </section>
          </>
        )}

        {activePage === 'Pointer Settings' && (
          <section className="setting-card">
            <h3>Pointer Speed</h3>
            <p>Adjust the pointer sensitivity.</p>

            <label>
              Speed: {settings.pointerSpeed}
              <input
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
            </label>

            <hr />

            <label className="toggle-row">
              <span>Tap to click</span>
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
            </label>

            <label className="toggle-row">
              <span>Natural scrolling</span>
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
            </label>
          </section>
        )}

        {activePage === 'Gesture Settings' && (
          <section className="setting-card">
            <h3>Three-finger gesture</h3>
            <select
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

            <hr />

            <h3>Four-finger gesture</h3>
            <select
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
          </section>
        )}

        {activePage === 'Device Settings' && (
          <section className="setting-card">
            <h3>Device Information</h3>
            <p>Device: Wireless Trackpad</p>
            <p>Controller: ESP32-S3</p>
            <p>Connection: Not connected</p>
            <p>Bluetooth HID: Pending firmware integration</p>
            <p>BLE GATT: Pending firmware integration</p>

            <hr />

            <button onClick={restoreDefaults}>
              Restore Default Settings
            </button>
          </section>
        )}

        <p className="notice">
          Prototype mode. Settings are saved locally in the application.
          They are not yet transmitted to the ESP32-S3.
        </p>
      </main>
    </div>
  )
}

export default App
