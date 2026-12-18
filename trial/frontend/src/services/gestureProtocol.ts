import type {
  FingerCount,
  GestureAction,
  GestureCapabilities,
  GestureDirection,
  GestureMapping,
  GestureProfile,
  GestureType,
  TrackpadAction,
} from '../types/gestures'

export const GESTURE_CONFIGURATION_UUID =
  '12345678-1234-1234-1234-1234567890ae'
export const GESTURE_CAPABILITIES_UUID =
  '12345678-1234-1234-1234-1234567890af'

export const GESTURE_MODIFIERS = [
  { bit: 0x01, label: 'Ctrl' },
  { bit: 0x02, label: 'Shift' },
  { bit: 0x04, label: 'Alt' },
  { bit: 0x08, label: 'Windows' },
] as const

export const SHORTCUT_KEYS = [
  { label: 'A', code: 0x04 },
  { label: 'B', code: 0x05 },
  { label: 'C', code: 0x06 },
  { label: 'D', code: 0x07 },
  { label: 'E', code: 0x08 },
  { label: 'F', code: 0x09 },
  { label: 'G', code: 0x0a },
  { label: 'H', code: 0x0b },
  { label: 'I', code: 0x0c },
  { label: 'J', code: 0x0d },
  { label: 'K', code: 0x0e },
  { label: 'L', code: 0x0f },
  { label: 'M', code: 0x10 },
  { label: 'N', code: 0x11 },
  { label: 'O', code: 0x12 },
  { label: 'P', code: 0x13 },
  { label: 'Q', code: 0x14 },
  { label: 'R', code: 0x15 },
  { label: 'S', code: 0x16 },
  { label: 'T', code: 0x17 },
  { label: 'U', code: 0x18 },
  { label: 'V', code: 0x19 },
  { label: 'W', code: 0x1a },
  { label: 'X', code: 0x1b },
  { label: 'Y', code: 0x1c },
  { label: 'Z', code: 0x1d },
  { label: '1', code: 0x1e },
  { label: '2', code: 0x1f },
  { label: '3', code: 0x20 },
  { label: '4', code: 0x21 },
  { label: '5', code: 0x22 },
  { label: '6', code: 0x23 },
  { label: '7', code: 0x24 },
  { label: '8', code: 0x25 },
  { label: '9', code: 0x26 },
  { label: '0', code: 0x27 },
  { label: 'Enter', code: 0x28 },
  { label: 'Escape', code: 0x29 },
  { label: 'Backspace', code: 0x2a },
  { label: 'Tab', code: 0x2b },
  { label: 'Space', code: 0x2c },
  { label: '-', code: 0x2d },
  { label: '=', code: 0x2e },
  { label: 'F1', code: 0x3a },
  { label: 'F2', code: 0x3b },
  { label: 'F3', code: 0x3c },
  { label: 'F4', code: 0x3d },
  { label: 'F5', code: 0x3e },
  { label: 'F6', code: 0x3f },
  { label: 'F7', code: 0x40 },
  { label: 'F8', code: 0x41 },
  { label: 'F9', code: 0x42 },
  { label: 'F10', code: 0x43 },
  { label: 'F11', code: 0x44 },
  { label: 'F12', code: 0x45 },
  { label: 'Print Screen', code: 0x46 },
  { label: 'Home', code: 0x4a },
  { label: 'Page Up', code: 0x4b },
  { label: 'Delete', code: 0x4c },
  { label: 'End', code: 0x4d },
  { label: 'Page Down', code: 0x4e },
  { label: 'Right Arrow', code: 0x4f },
  { label: 'Left Arrow', code: 0x50 },
  { label: 'Down Arrow', code: 0x51 },
  { label: 'Up Arrow', code: 0x52 },
] as const

export interface GestureActionOption {
  id: string
  category: string
  label: string
  action: GestureAction
}

function keyboard(
  modifiers: number,
  keyCode: number
): GestureAction {
  return { kind: 'keyboard', modifiers, keyCode }
}

function trackpad(operation: TrackpadAction): GestureAction {
  return { kind: 'trackpad', operation }
}

export const GESTURE_ACTIONS: GestureActionOption[] = [
  {
    id: 'show-desktop',
    category: 'Windows navigation',
    label: 'Show desktop',
    action: keyboard(0x08, 0x07),
  },
  {
    id: 'task-view',
    category: 'Windows navigation',
    label: 'Task View',
    action: keyboard(0x08, 0x2b),
  },
  {
    id: 'desktop-left',
    category: 'Windows navigation',
    label: 'Previous virtual desktop',
    action: keyboard(0x09, 0x50),
  },
  {
    id: 'desktop-right',
    category: 'Windows navigation',
    label: 'Next virtual desktop',
    action: keyboard(0x09, 0x4f),
  },
  {
    id: 'switch-apps',
    category: 'Windows navigation',
    label: 'Switch applications',
    action: keyboard(0x04, 0x2b),
  },
  {
    id: 'start-menu',
    category: 'Windows navigation',
    label: 'Open Start menu',
    action: keyboard(0x08, 0),
  },
  {
    id: 'settings',
    category: 'Windows navigation',
    label: 'Open Settings',
    action: keyboard(0x08, 0x0c),
  },
  {
    id: 'file-explorer',
    category: 'Windows navigation',
    label: 'Open File Explorer',
    action: keyboard(0x08, 0x08),
  },
  {
    id: 'lock-windows',
    category: 'Windows navigation',
    label: 'Lock Windows',
    action: keyboard(0x08, 0x0f),
  },
  {
    id: 'screenshot',
    category: 'Screenshots and productivity',
    label: 'Take a screenshot',
    action: keyboard(0, 0x46),
  },
  {
    id: 'selected-screenshot',
    category: 'Screenshots and productivity',
    label: 'Capture a screen area',
    action: keyboard(0x0a, 0x16),
  },
  {
    id: 'snipping-tool',
    category: 'Screenshots and productivity',
    label: 'Open Snipping Tool',
    action: keyboard(0x0a, 0x16),
  },
  {
    id: 'copy',
    category: 'Screenshots and productivity',
    label: 'Copy',
    action: keyboard(0x01, 0x06),
  },
  {
    id: 'paste',
    category: 'Screenshots and productivity',
    label: 'Paste',
    action: keyboard(0x01, 0x19),
  },
  {
    id: 'undo',
    category: 'Screenshots and productivity',
    label: 'Undo',
    action: keyboard(0x01, 0x1d),
  },
  {
    id: 'redo',
    category: 'Screenshots and productivity',
    label: 'Redo',
    action: keyboard(0x01, 0x1c),
  },
  {
    id: 'minimize-window',
    category: 'Screenshots and productivity',
    label: 'Minimize window',
    action: keyboard(0x08, 0x51),
  },
  {
    id: 'maximize-window',
    category: 'Screenshots and productivity',
    label: 'Maximize window',
    action: keyboard(0x08, 0x52),
  },
  {
    id: 'close-window',
    category: 'Screenshots and productivity',
    label: 'Close active window',
    action: keyboard(0x04, 0x3d),
  },
  {
    id: 'next-tab',
    category: 'Screenshots and productivity',
    label: 'Next tab',
    action: keyboard(0x01, 0x2b),
  },
  {
    id: 'previous-tab',
    category: 'Screenshots and productivity',
    label: 'Previous tab',
    action: keyboard(0x03, 0x2b),
  },
  {
    id: 'media-play-pause',
    category: 'Media controls',
    label: 'Play / pause',
    action: { kind: 'consumer', usageCode: 0x00cd },
  },
  {
    id: 'media-next',
    category: 'Media controls',
    label: 'Next track',
    action: { kind: 'consumer', usageCode: 0x00b5 },
  },
  {
    id: 'media-previous',
    category: 'Media controls',
    label: 'Previous track',
    action: { kind: 'consumer', usageCode: 0x00b6 },
  },
  {
    id: 'volume-up',
    category: 'Media controls',
    label: 'Volume up',
    action: { kind: 'consumer', usageCode: 0x00e9 },
  },
  {
    id: 'volume-down',
    category: 'Media controls',
    label: 'Volume down',
    action: { kind: 'consumer', usageCode: 0x00ea },
  },
  {
    id: 'mute',
    category: 'Media controls',
    label: 'Mute / unmute',
    action: { kind: 'consumer', usageCode: 0x00e2 },
  },
  {
    id: 'toggle-scrolling',
    category: 'Trackpad controls',
    label: 'Enable / disable scrolling',
    action: trackpad('toggle-scrolling'),
  },
  {
    id: 'sensitivity-up',
    category: 'Trackpad controls',
    label: 'Increase sensitivity',
    action: trackpad('sensitivity-up'),
  },
  {
    id: 'sensitivity-down',
    category: 'Trackpad controls',
    label: 'Decrease sensitivity',
    action: trackpad('sensitivity-down'),
  },
  {
    id: 'toggle-gestures',
    category: 'Trackpad controls',
    label: 'Toggle gesture recognition',
    action: trackpad('toggle-gestures'),
  },
  {
    id: 'toggle-natural-scrolling',
    category: 'Trackpad controls',
    label: 'Toggle natural scrolling',
    action: trackpad('toggle-natural-scrolling'),
  },
  {
    id: 'toggle-tap-to-click',
    category: 'Trackpad controls',
    label: 'Toggle tap to click',
    action: trackpad('toggle-tap-to-click'),
  },
  {
    id: 'set-sensitivity',
    category: 'Trackpad controls',
    label: 'Set sensitivity',
    action: { kind: 'trackpad', operation: 'set-sensitivity', value: 1.4 },
  },
  {
    id: 'left-click',
    category: 'Trackpad controls',
    label: 'Left click',
    action: trackpad('left-click'),
  },
  {
    id: 'right-click',
    category: 'Trackpad controls',
    label: 'Right click',
    action: trackpad('right-click'),
  },
  {
    id: 'double-click',
    category: 'Trackpad controls',
    label: 'Double click',
    action: trackpad('double-click'),
  },
  {
    id: 'disabled',
    category: 'No action',
    label: 'Disabled',
    action: { kind: 'disabled' },
  },
]

export const GESTURE_TYPE_LABELS: Record<GestureType, string> = {
  swipe: 'Swipe',
  tap: 'Tap',
  'double-tap': 'Double tap',
  'long-press': 'Long press',
  hold: 'Hold',
  release: 'Release after hold',
  'pinch-in': 'Pinch in',
  'pinch-out': 'Pinch out / spread',
}

export const GESTURE_DIRECTIONS: GestureDirection[] = [
  'up',
  'down',
  'left',
  'right',
]

const TYPE_CODES: Record<GestureType, number> = {
  swipe: 1,
  tap: 2,
  'double-tap': 3,
  'long-press': 4,
  hold: 5,
  release: 6,
  'pinch-in': 7,
  'pinch-out': 8,
}

const DIRECTION_CODES: Record<GestureDirection, number> = {
  up: 1,
  down: 2,
  left: 3,
  right: 4,
}

const TRACKPAD_ACTION_CODES: Record<TrackpadAction, number> = {
  'toggle-scrolling': 3,
  'sensitivity-up': 4,
  'sensitivity-down': 5,
  'toggle-gestures': 6,
  'toggle-natural-scrolling': 7,
  'toggle-tap-to-click': 8,
  'set-sensitivity': 9,
  'left-click': 10,
  'right-click': 11,
  'double-click': 12,
}

const FLAG_BITS = {
  enabled: 1 << 0,
  scrollingEnabled: 1 << 1,
  naturalScrolling: 1 << 2,
  tapToClick: 1 << 3,
  swipes: 1 << 4,
  taps: 1 << 5,
  holds: 1 << 6,
  pinches: 1 << 7,
} as const

function crc16Ccitt(bytes: Uint8Array): number {
  let crc = 0xffff
  for (const byte of bytes) {
    crc ^= byte << 8
    for (let bit = 0; bit < 8; bit += 1) {
      crc = crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1
      crc &= 0xffff
    }
  }
  return crc
}

function encodeAction(
  mapping: GestureMapping
): [number, number, number, number, number] {
  if (!mapping.enabled || mapping.action.kind === 'disabled') {
    return [0, 0, 0, 0, 0]
  }

  if (mapping.action.kind === 'keyboard') {
    return [
      1,
      mapping.action.modifiers,
      mapping.action.keyCode,
      0,
      0,
    ]
  }

  if (mapping.action.kind === 'consumer') {
    return [
      2,
      0,
      0,
      mapping.action.usageCode & 0xff,
      mapping.action.usageCode >> 8,
    ]
  }

  const actionCode = TRACKPAD_ACTION_CODES[mapping.action.operation]
  const parameter =
    mapping.action.operation === 'set-sensitivity'
      ? Math.round((mapping.action.value ?? 1.4) * 1000)
      : 0
  return [actionCode, 0, 0, parameter & 0xff, parameter >> 8]
}

function validateProfile(profile: GestureProfile): void {
  if (profile.mappings.length > 32) {
    throw new Error('A gesture profile can contain at most 32 mappings.')
  }
  if (
    !Number.isInteger(profile.swipeThreshold) ||
    profile.swipeThreshold < 20 ||
    profile.swipeThreshold > 180
  ) {
    throw new Error('Swipe threshold must be between 20 and 180.')
  }
  if (
    !Number.isInteger(profile.pinchThreshold) ||
    profile.pinchThreshold < 8 ||
    profile.pinchThreshold > 120
  ) {
    throw new Error('Pinch threshold must be between 8 and 120.')
  }
  if (
    !Number.isInteger(profile.holdDurationMs) ||
    profile.holdDurationMs < 200 ||
    profile.holdDurationMs > 2000
  ) {
    throw new Error('Hold duration must be between 200 and 2000 ms.')
  }
  if (
    !Number.isInteger(profile.doubleTapWindowMs) ||
    profile.doubleTapWindowMs < 200 ||
    profile.doubleTapWindowMs > 700
  ) {
    throw new Error('Double-tap interval must be between 200 and 700 ms.')
  }

  const keys = new Set<string>()
  for (const mapping of profile.mappings) {
    if (
      ![1, 2].includes(mapping.fingers) ||
      !(mapping.type in TYPE_CODES)
    ) {
      throw new Error('The gesture mapping contains an unsupported gesture.')
    }
    const direction = mapping.type === 'swipe' ? mapping.direction : null
    if (
      mapping.type === 'swipe' &&
      (!direction || !(direction in DIRECTION_CODES))
    ) {
      throw new Error('Every swipe mapping needs a direction.')
    }
    if (mapping.type !== 'swipe' && mapping.direction) {
      throw new Error('Only swipe mappings can have a direction.')
    }
    const holdTrigger =
      mapping.type === 'long-press' || mapping.type === 'hold'
        ? 'hold-trigger'
        : mapping.type
    const key = `${mapping.fingers}:${holdTrigger}:${direction ?? ''}`
    if (keys.has(key)) {
      throw new Error(
        'Each gesture can only have one mapping per finger count. Long press and hold share a trigger.'
      )
    }
    keys.add(key)

    if (mapping.enabled && mapping.action.kind === 'keyboard') {
      if (
        !Number.isInteger(mapping.action.modifiers) ||
        !Number.isInteger(mapping.action.keyCode) ||
        mapping.action.modifiers < 0 ||
        mapping.action.modifiers > 0x1f ||
        mapping.action.keyCode < 0 ||
        mapping.action.keyCode > 0x65 ||
        (mapping.action.keyCode === 0 && mapping.action.modifiers === 0)
      ) {
        throw new Error('The custom keyboard shortcut is invalid.')
      }
    }
    if (
      mapping.enabled &&
      mapping.action.kind === 'consumer' &&
      (!Number.isInteger(mapping.action.usageCode) ||
        mapping.action.usageCode < 1 ||
        mapping.action.usageCode > 0x03ff)
    ) {
      throw new Error('The media action is invalid.')
    }
    if (
      mapping.enabled &&
      mapping.action.kind === 'trackpad' &&
      !(mapping.action.operation in TRACKPAD_ACTION_CODES)
    ) {
      throw new Error('The trackpad action is unsupported.')
    }
    if (
      mapping.enabled &&
      mapping.action.kind !== 'keyboard' &&
      mapping.action.kind !== 'consumer' &&
      mapping.action.kind !== 'trackpad' &&
      mapping.action.kind !== 'disabled'
    ) {
      throw new Error('The selected gesture action is unsupported.')
    }
    if (
      mapping.enabled &&
      mapping.action.kind === 'trackpad' &&
      mapping.action.operation === 'set-sensitivity' &&
      (!Number.isFinite(mapping.action.value ?? 1.4) ||
        (mapping.action.value ?? 1.4) < 0.5 ||
        (mapping.action.value ?? 1.4) > 3.0)
    ) {
      throw new Error('Sensitivity must be between 0.5 and 3.0.')
    }
  }
}

export function encodeGestureConfiguration(
  profile: GestureProfile
): Uint8Array {
  validateProfile(profile)
  let flags = 0
  if (profile.enabled) flags |= FLAG_BITS.enabled
  if (profile.scrollingEnabled) flags |= FLAG_BITS.scrollingEnabled
  if (profile.naturalScrolling) flags |= FLAG_BITS.naturalScrolling
  if (profile.tapToClick) flags |= FLAG_BITS.tapToClick
  if (profile.categories.swipes) flags |= FLAG_BITS.swipes
  if (profile.categories.taps) flags |= FLAG_BITS.taps
  if (profile.categories.holds) flags |= FLAG_BITS.holds
  if (profile.categories.pinches) flags |= FLAG_BITS.pinches

  const bytes = new Uint8Array(11 + profile.mappings.length * 8 + 2)
  bytes.set([
    0x57,
    0x54,
    1,
    flags,
    profile.swipeThreshold,
    profile.pinchThreshold,
    profile.holdDurationMs & 0xff,
    profile.holdDurationMs >> 8,
    profile.doubleTapWindowMs & 0xff,
    profile.doubleTapWindowMs >> 8,
    profile.mappings.length,
  ])

  let offset = 11
  for (const mapping of profile.mappings) {
    const [actionCode, modifiers, keyCode, parameterLow, parameterHigh] =
      encodeAction(mapping)
    bytes.set(
      [
        mapping.fingers,
        TYPE_CODES[mapping.type],
        mapping.type === 'swipe' && mapping.direction
          ? DIRECTION_CODES[mapping.direction]
          : 0,
        actionCode,
        modifiers,
        keyCode,
        parameterLow,
        parameterHigh,
      ],
      offset
    )
    offset += 8
  }

  const crc = crc16Ccitt(bytes.subarray(0, offset))
  bytes[offset] = crc & 0xff
  bytes[offset + 1] = crc >> 8
  return bytes
}

export function decodeGestureCapabilities(
  value: DataView
): GestureCapabilities {
  if (value.byteLength < 6) {
    throw new Error('Gesture capabilities characteristic returned incomplete data.')
  }
  return {
    protocolVersion: value.getUint8(0),
    driverMaximumPoints: value.getUint8(1),
    observedFingerMask: value.getUint8(2),
    maximumObservedPoints: value.getUint8(3),
    activeFlags: value.getUint8(4),
    configurationGeneration: value.getUint8(5),
  }
}

export function decodeGestureConfigWriteResult(
  value: DataView
): number {
  if (value.byteLength < 3 || value.getUint8(0) !== 1) {
    throw new Error('Firmware returned an invalid gesture configuration response.')
  }
  if (value.getUint8(1) !== 0) {
    throw new Error('Firmware rejected the gesture configuration.')
  }
  return value.getUint8(2)
}

export function createGestureMapping(
  id: string,
  type: GestureType,
  action: GestureAction = { kind: 'disabled' }
): GestureMapping {
  return {
    id,
    enabled: action.kind !== 'disabled',
    fingers: 2,
    type,
    direction: type === 'swipe' ? 'up' : null,
    action,
  }
}

export function describeGestureAction(action: GestureAction): string {
  if (action.kind === 'disabled') return 'Disabled'
  if (action.kind === 'keyboard') {
    return (
      GESTURE_ACTIONS.find(
        (option) =>
          option.action.kind === 'keyboard' &&
          option.action.modifiers === action.modifiers &&
          option.action.keyCode === action.keyCode
      )?.label ?? 'Custom keyboard shortcut'
    )
  }
  if (action.kind === 'consumer') {
    return GESTURE_ACTIONS.find(
      (option) =>
        option.action.kind === 'consumer' &&
        option.action.usageCode === action.usageCode
    )?.label ?? 'Media control'
  }
  if (action.kind === 'trackpad') {
    return GESTURE_ACTIONS.find(
      (option) =>
        option.action.kind === 'trackpad' &&
        option.action.operation === action.operation
    )?.label ?? 'Trackpad control'
  }
  return 'Custom action'
}

export function actionForOption(id: string): GestureAction {
  const action = GESTURE_ACTIONS.find((option) => option.id === id)?.action
  return action ? { ...action } : { kind: 'disabled' }
}

export function optionIdForAction(action: GestureAction): string {
  if (
    action.kind === 'trackpad' &&
    action.operation === 'set-sensitivity'
  ) {
    return 'set-sensitivity'
  }
  return (
    GESTURE_ACTIONS.find(
      (option) => JSON.stringify(option.action) === JSON.stringify(action)
    )?.id ?? (action.kind === 'disabled' ? 'disabled' : 'custom')
  )
}

export function decodeGestureConfiguration(value: DataView): GestureProfile {
  const bytes = new Uint8Array(value.buffer, value.byteOffset, value.byteLength)
  if (bytes.length < 13 || bytes[0] !== 0x57 || bytes[1] !== 0x54 || bytes[2] !== 1 ||
      bytes[10] > 32 || bytes.length !== 13 + bytes[10] * 8 ||
      crc16Ccitt(bytes.subarray(0, -2)) !== value.getUint16(bytes.length - 2, true)) {
    throw new Error('Invalid trackpad configuration snapshot.')
  }
  const flag = (bit: number) => Boolean(bytes[3] & bit)
  const mappings: GestureMapping[] = []
  for (let i = 0; i < bytes[10]; i++) {
    const o = 11 + i * 8
    const type = (Object.keys(TYPE_CODES) as GestureType[]).find(t => TYPE_CODES[t] === bytes[o + 1])
    const direction = (Object.keys(DIRECTION_CODES) as GestureDirection[]).find(d => DIRECTION_CODES[d] === bytes[o + 2])
    if (!type || ![1, 2].includes(bytes[o]) || (bytes[o + 2] !== 0 && !direction)) throw new Error('Unsupported gesture snapshot.')
    const code = bytes[o + 3]
    const parameter = value.getUint16(o + 6, true)
    let action: GestureAction
    if (code === 0) action = { kind: 'disabled' }
    else if (code === 1) action = { kind: 'keyboard', modifiers: bytes[o + 4], keyCode: bytes[o + 5] }
    else if (code === 2) action = { kind: 'consumer', usageCode: parameter }
    else {
      const operation = (Object.keys(TRACKPAD_ACTION_CODES) as TrackpadAction[]).find(k => TRACKPAD_ACTION_CODES[k] === code)
      if (!operation) throw new Error('Unsupported gesture action.')
      action = operation === 'set-sensitivity' ? { kind: 'trackpad', operation, value: parameter / 1000 } : { kind: 'trackpad', operation }
    }
    mappings.push({ id: 'device-' + i, fingers: bytes[o] as FingerCount, type, direction: direction ?? null, enabled: code !== 0, action })
  }
  const profile: GestureProfile = {
    id: 'device-current', name: 'Trackpad configuration',
    enabled: flag(FLAG_BITS.enabled), scrollingEnabled: flag(FLAG_BITS.scrollingEnabled),
    naturalScrolling: flag(FLAG_BITS.naturalScrolling), tapToClick: flag(FLAG_BITS.tapToClick),
    categories: { swipes: flag(FLAG_BITS.swipes), taps: flag(FLAG_BITS.taps), holds: flag(FLAG_BITS.holds), pinches: flag(FLAG_BITS.pinches) },
    swipeThreshold: bytes[4], pinchThreshold: bytes[5],
    holdDurationMs: value.getUint16(6, true), doubleTapWindowMs: value.getUint16(8, true), mappings,
  }
  validateProfile(profile)
  return profile
}
