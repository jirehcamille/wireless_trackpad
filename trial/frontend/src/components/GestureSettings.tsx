import { useState } from 'react'

import {
  actionForOption,
  describeGestureAction,
  GESTURE_ACTIONS,
  GESTURE_DIRECTIONS,
  GESTURE_MODIFIERS,
  GESTURE_TYPE_LABELS,
  optionIdForAction,
  SHORTCUT_KEYS,
} from '../services/gestureProtocol'

import type {
  FingerCount,
  GestureAction,
  GestureCapabilities,
  GestureDirection,
  GestureMapping,
  GestureProfile,
  GestureType,
} from '../types/gestures'

interface GestureSettingsProps {
  profiles: GestureProfile[]
  profile: GestureProfile
  capabilities: GestureCapabilities | null
  capabilitiesError: string | null
  connected: boolean
  configurationSupported: boolean
  onSelectProfile: (id: string) => void
  onProfileChange: (profile: GestureProfile) => void
  onAddProfile: () => void
  onDeleteProfile: () => void
  onRestoreDefaults: () => void
}

const ACTION_CATEGORIES = Array.from(
  new Set(GESTURE_ACTIONS.map((option) => option.category))
)
const FINGER_COUNTS: FingerCount[] = [1, 2, 3, 4, 5]
const GESTURE_TYPES = Object.keys(GESTURE_TYPE_LABELS) as GestureType[]

function gestureKey(mapping: GestureMapping): string {
  return `${mapping.fingers}:${mapping.type}:${mapping.direction ?? ''}`
}

function formatAction(action: GestureAction): string {
  if (action.kind !== 'keyboard') return describeGestureAction(action)
  const modifiers: string[] = GESTURE_MODIFIERS.filter(
    (modifier) => action.modifiers & modifier.bit
  ).map((modifier) => modifier.label)
  const key = SHORTCUT_KEYS.find((candidate) => candidate.code === action.keyCode)
  if (key) modifiers.push(key.label)
  return modifiers.join(' + ') || 'Custom shortcut'
}

function observedFingerCount(
  capabilities: GestureCapabilities | null,
  fingers: FingerCount
): boolean {
  return Boolean(
    capabilities &&
      capabilities.observedFingerMask & (1 << (fingers - 1))
  )
}

export function GestureSettings({
  profiles,
  profile,
  capabilities,
  capabilitiesError,
  connected,
  configurationSupported,
  onSelectProfile,
  onProfileChange,
  onAddProfile,
  onDeleteProfile,
  onRestoreDefaults,
}: GestureSettingsProps) {
  const [conflictMessage, setConflictMessage] = useState('')

  function updateMapping(
    id: string,
    changes: Partial<GestureMapping>
  ) {
    const original = profile.mappings.find((item) => item.id === id)
    if (!original) return

    const candidate = { ...original, ...changes }
    if (candidate.enabled) {
      const conflict = profile.mappings.some(
        (item) =>
          item.id !== id &&
          item.enabled &&
          gestureKey(item) === gestureKey(candidate)
      )
      if (conflict) {
        setConflictMessage(
          'That gesture already has an action in this profile. Choose a different gesture or disable the other mapping.'
        )
        return
      }
    }

    setConflictMessage('')
    onProfileChange({
      ...profile,
      mappings: profile.mappings.map((item) =>
        item.id === id ? candidate : item
      ),
    })
  }

  function updateCategory(
    category: keyof GestureProfile['categories'],
    enabled: boolean
  ) {
    onProfileChange({
      ...profile,
      categories: {
        ...profile.categories,
        [category]: enabled,
      },
    })
  }

  function updateShortcut(
    mapping: GestureMapping,
    changes: Partial<Extract<GestureAction, { kind: 'keyboard' }>>
  ) {
    const action: GestureAction =
      mapping.action.kind === 'keyboard'
        ? { ...mapping.action, ...changes }
        : { kind: 'keyboard', modifiers: 0, keyCode: 0x04, ...changes }
    updateMapping(mapping.id, { action, enabled: true })
  }

  function addMapping() {
    if (profile.mappings.length >= 32) {
      setConflictMessage('A profile can contain at most 32 gestures.')
      return
    }
    const next: GestureMapping = {
      id: `gesture-${Date.now()}-${Math.random().toString(16).slice(2)}`,
      enabled: false,
      fingers: 3,
      type: 'swipe',
      direction: 'up',
      action: { kind: 'disabled' },
    }
    onProfileChange({
      ...profile,
      mappings: [...profile.mappings, next],
    })
    setConflictMessage('')
  }

  function removeMapping(id: string) {
    onProfileChange({
      ...profile,
      mappings: profile.mappings.filter((item) => item.id !== id),
    })
    setConflictMessage('')
  }

  function handleActionChange(mapping: GestureMapping, id: string) {
    if (id === 'custom') {
      updateShortcut(mapping, {})
      return
    }
    const action = actionForOption(id)
    updateMapping(mapping.id, {
      action,
      enabled: action.kind !== 'disabled',
    })
  }

  const observedCounts = FINGER_COUNTS.filter((count) =>
    observedFingerCount(capabilities, count)
  )

  return (
    <div className="gesture-settings-content">
      <section className="panel gesture-hardware-panel">
        <div className="panel-heading">
          <div>
            <h2>Gesture hardware</h2>
            <p className="panel-description">
              The driver can read up to {capabilities?.driverMaximumPoints ?? 5}{' '}
              touch points. The fitted controller is not identified, so only
              counts seen in a live touch are verified for this device.
            </p>
          </div>
          <span
            className={`value-tag ${
              configurationSupported ? 'capability-tag-ready' : ''
            }`}
          >
            {configurationSupported
              ? 'Firmware configuration available'
              : connected
                ? 'Firmware lacks gesture configuration'
                : 'Connect the trackpad'}
          </span>
        </div>

        <div className="gesture-capability-summary">
          <div>
            <strong>Observed together</strong>
            <span>
              {observedCounts.length > 0
                ? observedCounts.map((count) => `${count} fingers`).join(', ')
                : 'No multi-finger count observed yet'}
            </span>
          </div>
          <div>
            <strong>Not yet verified</strong>
            <span>
              {FINGER_COUNTS.filter(
                (count) => !observedFingerCount(capabilities, count)
              )
                .map((count) => `${count} fingers`)
                .join(', ') || 'None'}
            </span>
          </div>
        </div>
        <p className="gesture-hardware-note">
          Unverified counts remain selectable but may not be reported by the
          physical touch controller. Five-finger gestures are conditional, not
          guaranteed.
        </p>
        {capabilitiesError && (
          <p className="gesture-conflict" role="alert">
            {capabilitiesError}
          </p>
        )}
      </section>

      <section className="panel gesture-profile-panel">
        <div className="gesture-profile-heading">
          <div>
            <h2>Gesture profiles</h2>
            <p className="panel-description">
              Profiles are stored in this browser. Select Save Changes to transfer the active profile to your trackpad.
            </p>
          </div>
          <div className="gesture-profile-actions">
            <select
              aria-label="Active gesture profile"
              value={profile.id}
              onChange={(event) => onSelectProfile(event.target.value)}
            >
              {profiles.map((item) => (
                <option key={item.id} value={item.id}>
                  {item.name}
                </option>
              ))}
            </select>
            <button className="secondary-button" onClick={onAddProfile}>
              Duplicate profile
            </button>
            <button
              className="secondary-button"
              onClick={onDeleteProfile}
              disabled={profiles.length < 2}
            >
              Delete
            </button>
          </div>
        </div>

        <label className="gesture-profile-name">
          Profile name
          <input
            value={profile.name}
            maxLength={32}
            onChange={(event) =>
              onProfileChange({ ...profile, name: event.target.value })
            }
          />
        </label>

        <div className="gesture-profile-actions">
          <button className="text-button" onClick={onRestoreDefaults}>
            Restore defaults for this profile
          </button>
          <label className="inline-toggle">
            <input
              type="checkbox"
              checked={profile.enabled}
              onChange={(event) =>
                onProfileChange({
                  ...profile,
                  enabled: event.target.checked,
                })
              }
            />
            Gesture recognition enabled
          </label>
        </div>
      </section>

      <section className="panel gesture-controls-panel">
        <div className="panel-heading">
          <h2>Recognition controls</h2>
        </div>
        <p className="panel-description">
          These values tune the firmware recognizer. Use larger thresholds if
          ordinary movement triggers gestures.
        </p>

        <div className="gesture-category-grid">
          {(
            [
              ['swipes', 'Directional swipes'],
              ['taps', 'Multi-finger taps'],
              ['holds', 'Long press and hold'],
              ['pinches', 'Pinch and spread'],
            ] as const
          ).map(([key, label]) => (
            <label className="inline-toggle" key={key}>
              <input
                type="checkbox"
                checked={profile.categories[key]}
                onChange={(event) =>
                  updateCategory(key, event.target.checked)
                }
              />
              {label}
            </label>
          ))}
        </div>

        <div className="gesture-category-grid">
          <label className="inline-toggle">
            <input
              type="checkbox"
              checked={profile.scrollingEnabled}
              onChange={(event) =>
                onProfileChange({
                  ...profile,
                  scrollingEnabled: event.target.checked,
                })
              }
            />
            Two-finger scrolling
          </label>
          <label className="inline-toggle">
            <input
              type="checkbox"
              checked={profile.naturalScrolling}
              onChange={(event) =>
                onProfileChange({
                  ...profile,
                  naturalScrolling: event.target.checked,
                })
              }
            />
            Natural scrolling
          </label>
          <label className="inline-toggle">
            <input
              type="checkbox"
              checked={profile.tapToClick}
              onChange={(event) =>
                onProfileChange({
                  ...profile,
                  tapToClick: event.target.checked,
                })
              }
            />
            Tap to click
          </label>
        </div>

        <div className="gesture-threshold-grid">
          <label className="gesture-range">
            <span>
              Swipe distance <strong>{profile.swipeThreshold} px</strong>
            </span>
            <input
              type="range"
              min="20"
              max="180"
              step="5"
              value={profile.swipeThreshold}
              onChange={(event) =>
                onProfileChange({
                  ...profile,
                  swipeThreshold: Number(event.target.value),
                })
              }
            />
          </label>
          <label className="gesture-range">
            <span>
              Pinch distance <strong>{profile.pinchThreshold} px</strong>
            </span>
            <input
              type="range"
              min="8"
              max="120"
              step="2"
              value={profile.pinchThreshold}
              onChange={(event) =>
                onProfileChange({
                  ...profile,
                  pinchThreshold: Number(event.target.value),
                })
              }
            />
          </label>
          <label className="gesture-range">
            <span>
              Hold duration <strong>{profile.holdDurationMs} ms</strong>
            </span>
            <input
              type="range"
              min="200"
              max="2000"
              step="50"
              value={profile.holdDurationMs}
              onChange={(event) =>
                onProfileChange({
                  ...profile,
                  holdDurationMs: Number(event.target.value),
                })
              }
            />
          </label>
          <label className="gesture-range">
            <span>
              Double-tap interval{' '}
              <strong>{profile.doubleTapWindowMs} ms</strong>
            </span>
            <input
              type="range"
              min="200"
              max="700"
              step="25"
              value={profile.doubleTapWindowMs}
              onChange={(event) =>
                onProfileChange({
                  ...profile,
                  doubleTapWindowMs: Number(event.target.value),
                })
              }
            />
          </label>
        </div>
      </section>

      <section className="panel gesture-mappings-panel">
        <div className="gesture-profile-heading">
          <div>
            <h2>Gesture actions</h2>
            <p className="panel-description">
              Choose a finger count, gesture, and action. Two-finger swipe
              mappings take priority over two-finger scrolling.
            </p>
          </div>
          <button className="secondary-button" onClick={addMapping}>
            Add gesture
          </button>
        </div>

        {conflictMessage && (
          <p className="gesture-conflict" role="alert">
            {conflictMessage}
          </p>
        )}

        <div className="gesture-mapping-list">
          {profile.mappings.map((mapping) => {
            const fingerObserved = observedFingerCount(
              capabilities,
              mapping.fingers
            )
            const actionOptionId = optionIdForAction(mapping.action)
            const isCustomShortcut =
              mapping.action.kind === 'keyboard' &&
              actionOptionId === 'custom'
            return (
              <article className="gesture-mapping" key={mapping.id}>
                <div className="gesture-mapping-heading">
                  <label className="inline-toggle">
                    <input
                      type="checkbox"
                      checked={mapping.enabled}
                      onChange={(event) =>
                        updateMapping(mapping.id, {
                          enabled: event.target.checked,
                          action: event.target.checked
                            ? mapping.action.kind === 'disabled'
                              ? actionForOption('task-view')
                              : mapping.action
                            : mapping.action,
                        })
                      }
                    />
                    {mapping.enabled ? 'Enabled' : 'Disabled'}
                  </label>
                  <span
                    className={`capability-tag ${
                      fingerObserved ? 'capability-tag-ready' : ''
                    }`}
                  >
                    {fingerObserved ? 'Observed' : 'Not verified'}
                  </span>
                  <button
                    className="text-button"
                    onClick={() => removeMapping(mapping.id)}
                    aria-label={`Remove ${mapping.fingers}-finger gesture`}
                  >
                    Remove
                  </button>
                </div>

                <div className="gesture-mapping-fields">
                  <label>
                    Fingers
                    <select
                      value={mapping.fingers}
                      onChange={(event) =>
                        updateMapping(mapping.id, {
                          fingers: Number(event.target.value) as FingerCount,
                        })
                      }
                    >
                      {FINGER_COUNTS.map((count) => (
                        <option
                          key={count}
                          value={count}
                          disabled={
                            capabilities !== null &&
                            count > capabilities.driverMaximumPoints
                          }
                        >
                          {count} fingers
                          {observedFingerCount(capabilities, count)
                            ? ' · observed'
                            : ' · unverified'}
                        </option>
                      ))}
                    </select>
                  </label>

                  <label>
                    Gesture
                    <select
                      value={mapping.type}
                      onChange={(event) => {
                        const type = event.target.value as GestureType
                        updateMapping(mapping.id, {
                          type,
                          direction: type === 'swipe' ? 'up' : null,
                        })
                      }}
                    >
                      {GESTURE_TYPES.map((type) => (
                        <option key={type} value={type}>
                          {GESTURE_TYPE_LABELS[type]}
                        </option>
                      ))}
                    </select>
                  </label>

                  {mapping.type === 'swipe' && (
                    <label>
                      Direction
                      <select
                        value={mapping.direction ?? 'up'}
                        onChange={(event) =>
                          updateMapping(mapping.id, {
                            direction: event.target.value as GestureDirection,
                          })
                        }
                      >
                        {GESTURE_DIRECTIONS.map((direction) => (
                          <option key={direction} value={direction}>
                            {direction[0].toUpperCase() + direction.slice(1)}
                          </option>
                        ))}
                      </select>
                    </label>
                  )}

                  <label>
                    Action
                    <select
                      value={actionOptionId}
                      onChange={(event) =>
                        handleActionChange(mapping, event.target.value)
                      }
                    >
                      {ACTION_CATEGORIES.map((category) => (
                        <optgroup label={category} key={category}>
                          {GESTURE_ACTIONS.filter(
                            (option) => option.category === category
                          ).map((option) => (
                            <option key={option.id} value={option.id}>
                              {option.label}
                            </option>
                          ))}
                        </optgroup>
                      ))}
                      <optgroup label="Custom shortcut">
                        <option value="custom">Choose a key combination…</option>
                      </optgroup>
                    </select>
                  </label>
                </div>

                {mapping.action.kind === 'trackpad' &&
                  mapping.action.operation === 'set-sensitivity' && (
                    <label className="gesture-range gesture-sensitivity-range">
                      Set sensitivity{' '}
                      <strong>
                        {(mapping.action.value ?? 1.4).toFixed(1)}x
                      </strong>
                      <input
                        type="range"
                        min="0.5"
                        max="3"
                        step="0.1"
                        value={mapping.action.value ?? 1.4}
                        onChange={(event) =>
                          updateMapping(mapping.id, {
                            action: {
                              kind: 'trackpad',
                              operation: 'set-sensitivity',
                              value: Number(event.target.value),
                            },
                          })
                        }
                      />
                    </label>
                  )}

                {isCustomShortcut && mapping.action.kind === 'keyboard' && (
                  <div className="custom-shortcut">
                    <span>Modifier keys</span>
                    <div className="shortcut-modifiers">
                      {GESTURE_MODIFIERS.map((modifier) => (
                        <label className="inline-toggle" key={modifier.bit}>
                          <input
                            type="checkbox"
                            checked={
                              (mapping.action.kind === 'keyboard' &&
                                (mapping.action.modifiers & modifier.bit)) !==
                              0
                            }
                            onChange={(event) =>
                              updateShortcut(mapping, {
                                modifiers: event.target.checked
                                  ? mapping.action.kind === 'keyboard'
                                    ? mapping.action.modifiers | modifier.bit
                                    : modifier.bit
                                  : mapping.action.kind === 'keyboard'
                                    ? mapping.action.modifiers &
                                      ~modifier.bit
                                    : 0,
                              })
                            }
                          />
                          {modifier.label}
                        </label>
                      ))}
                    </div>
                    <label>
                      Key
                      <select
                        value={
                          mapping.action.kind === 'keyboard'
                            ? mapping.action.keyCode
                            : 0x04
                        }
                        onChange={(event) =>
                          updateShortcut(mapping, {
                            keyCode: Number(event.target.value),
                          })
                        }
                      >
                        {SHORTCUT_KEYS.map((key) => (
                          <option key={key.code} value={key.code}>
                            {key.label}
                          </option>
                        ))}
                      </select>
                    </label>
                  </div>
                )}
              </article>
            )
          })}
        </div>
      </section>

      <section className="panel gesture-preview-panel">
        <div className="panel-heading">
          <h2>Configuration preview</h2>
        </div>
        <p className="panel-description">
          Preview shows enabled mappings. To test them, perform the gesture on
          the connected trackpad; the browser cannot emulate physical touch.
        </p>
        <ul className="gesture-preview-list">
          {profile.mappings
            .filter((mapping) => mapping.enabled)
            .map((mapping) => (
              <li key={mapping.id}>
                <span>
                  {mapping.fingers} fingers ·{' '}
                  {GESTURE_TYPE_LABELS[mapping.type]}
                  {mapping.direction
                    ? ` ${mapping.direction}`
                    : ''}
                </span>
                <strong>{formatAction(mapping.action)}</strong>
              </li>
            ))}
          {profile.mappings.every((mapping) => !mapping.enabled) && (
            <li>No gesture actions are enabled in this profile.</li>
          )}
        </ul>
      </section>
    </div>
  )
}
