
import './App.css'

function App() {
  return (
    <div className="app">
      <aside className="sidebar">
        <h2>Touchpad Manager</h2>

        <nav>
          <button className="nav-item active">Dashboard</button>
          <button className="nav-item">Pointer Settings</button>
          <button className="nav-item">Gesture Settings</button>
          <button className="nav-item">Device Settings</button>
        </nav>

        <div className="sidebar-footer">
          Windows Touchpad Manager
          <br />
          Version 0.1.0
        </div>
      </aside>

      <main className="main-content">
        <header className="header">
          <div>
            <h1>Dashboard</h1>
            <p>Manage your touchpad settings and preferences.</p>
          </div>
          <span className="status">Not Connected</span>
        </header>

        <section className="device-card">
          <div>
            <p className="eyebrow">CURRENT DEVICE</p>
            <h2>Built-in Touchpad</h2>
            <p>Windows touchpad</p>
          </div>
          <div className="device-icon">⌖</div>
        </section>

        <section className="settings-grid">
          <div className="setting-card">
            <h3>Pointer Settings</h3>
            <p>Adjust pointer speed, tapping, and scrolling.</p>
            <button>View Settings →</button>
          </div>

          <div className="setting-card">
            <h3>Gesture Settings</h3>
            <p>Customize three-finger and four-finger gestures.</p>
            <button>View Gestures →</button>
          </div>

          <div className="setting-card">
            <h3>Battery</h3>
            <p>Battery information will be available for the wireless device.</p>
            <span className="muted">Not available</span>
          </div>

          <div className="setting-card">
            <h3>Device Settings</h3>
            <p>Manage device preferences and restore defaults.</p>
            <button>View Settings →</button>
          </div>
        </section>

        <p className="notice">
          Interface prototype. Windows settings integration is not yet active.
        </p>
      </main>
    </div>
  )
}

export default App
