import type {
  GestureAction,
  GestureMapping,
  GestureProfile,
} from '../types/gestures'
import type { TrackpadSettings } from '../types/device'

const STORAGE_KEY = 'wireless-trackpad-settings'

function keyboard(
  modifiers: number,
  keyCode: number
): GestureAction {
  return { kind: 'keyboard', modifiers, keyCode }
}

function mapping(
  id: string,
  fingers: 1 | 2 | 3 | 4 | 5,
  direction: 'up' | 'down' | 'left' | 'right',
  action: GestureAction
): GestureMapping {
  return {
    id,
    enabled: true,
    fingers,
    type: 'swipe',
    direction,
    action,
  }
}

export function createDefaultGestureProfile(
  id = 'default',
  name = 'Default'
): GestureProfile {
  return {
    id,
    name,
    enabled: true,
    scrollingEnabled: true,
    naturalScrolling: true,
    tapToClick: true,
    categories: {
      swipes: true,
      taps: true,
      holds: true,
      pinches: true,
    },
    swipeThreshold: 70,
    pinchThreshold: 28,
    holdDurationMs: 600,
    doubleTapWindowMs: 350,
    mappings: [
      {
        id: 'default-1-tap',
        enabled: true,
        fingers: 1,
        type: 'tap',
        direction: null,
        action: { kind: 'trackpad', operation: 'left-click' },
      },
      {
        id: 'default-2-tap',
        enabled: true,
        fingers: 2,
        type: 'tap',
        direction: null,
        action: { kind: 'trackpad', operation: 'right-click' },
      },
      mapping('default-3-up', 3, 'up', keyboard(0x08, 0x2b)),
      mapping('default-3-down', 3, 'down', keyboard(0x08, 0x07)),
      mapping('default-3-left', 3, 'left', keyboard(0x09, 0x50)),
      mapping('default-3-right', 3, 'right', keyboard(0x09, 0x4f)),
      { id: 'default-2-pinch-in', enabled: true, fingers: 2, type: 'pinch-in', direction: null, action: keyboard(0x01, 0x2d) },
      { id: 'default-2-pinch-out', enabled: true, fingers: 2, type: 'pinch-out', direction: null, action: keyboard(0x01, 0x2e) },
      { id: 'default-3-tap', enabled: true, fingers: 3, type: 'tap', direction: null, action: keyboard(0, 0x46) },
      mapping('default-4-up', 4, 'up', { kind: 'consumer', usageCode: 233 }),
      mapping('default-4-down', 4, 'down', { kind: 'consumer', usageCode: 234 }),
      mapping('default-4-left', 4, 'left', { kind: 'consumer', usageCode: 182 }),
      mapping('default-4-right', 4, 'right', { kind: 'consumer', usageCode: 181 }),
      { id: 'default-4-tap', enabled: true, fingers: 4, type: 'tap', direction: null, action: { kind: 'consumer', usageCode: 205 } },
    ],
  }
}

function defaultSettings(): TrackpadSettings {
  return {
    pointerSpeed: 5,
    gestureProfiles: [createDefaultGestureProfile()],
    activeGestureProfileId: 'default',
  }
}

export const DEFAULT_SETTINGS: TrackpadSettings = defaultSettings()

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null
}

function isGestureAction(value: unknown): value is GestureAction {
  if (!isRecord(value) || typeof value.kind !== 'string') return false
  if (value.kind === 'disabled') return true
  if (value.kind === 'keyboard') {
    return (
      typeof value.modifiers === 'number' &&
      Number.isInteger(value.modifiers) &&
      typeof value.keyCode === 'number' &&
      Number.isInteger(value.keyCode)
    )
  }
  if (value.kind === 'consumer') {
    return (
      typeof value.usageCode === 'number' &&
      Number.isInteger(value.usageCode)
    )
  }
  if (value.kind === 'trackpad') {
    return (
      typeof value.operation === 'string' &&
      [
        'toggle-scrolling',
        'sensitivity-up',
        'sensitivity-down',
        'toggle-gestures',
        'toggle-natural-scrolling',
        'toggle-tap-to-click',
        'set-sensitivity',
        'left-click',
        'right-click',
        'double-click',
      ].includes(value.operation) &&
      (value.value === undefined || typeof value.value === 'number')
    )
  }
  return false
}

function isGestureProfile(value: unknown): value is GestureProfile {
  if (!isRecord(value) || !Array.isArray(value.mappings)) return false
  const categories = value.categories
  return (
    typeof value.id === 'string' &&
    typeof value.name === 'string' &&
    typeof value.enabled === 'boolean' &&
    typeof value.scrollingEnabled === 'boolean' &&
    typeof value.naturalScrolling === 'boolean' &&
    typeof value.tapToClick === 'boolean' &&
    isRecord(categories) &&
    typeof categories.swipes === 'boolean' &&
    typeof categories.taps === 'boolean' &&
    typeof categories.holds === 'boolean' &&
    typeof categories.pinches === 'boolean' &&
    typeof value.swipeThreshold === 'number' &&
    typeof value.pinchThreshold === 'number' &&
    typeof value.holdDurationMs === 'number' &&
    typeof value.doubleTapWindowMs === 'number' &&
    value.mappings.every((mappingValue) => {
      if (!isRecord(mappingValue) || !isRecord(mappingValue.action)) {
        return false
      }
      return (
        typeof mappingValue.id === 'string' &&
        typeof mappingValue.enabled === 'boolean' &&
        [1, 2, 3, 4, 5].includes(Number(mappingValue.fingers)) &&
        [
          'swipe',
          'tap',
          'double-tap',
          'long-press',
          'hold',
          'release',
          'pinch-in',
          'pinch-out',
        ].includes(String(mappingValue.type)) &&
        (mappingValue.direction === null ||
          ['up', 'down', 'left', 'right'].includes(
            String(mappingValue.direction)
          )) &&
        isGestureAction(mappingValue.action)
      )
    })
  )
}

function migrateLegacySettings(
  parsed: Record<string, unknown>
): TrackpadSettings {
  const settings = defaultSettings()
  const profile = settings.gestureProfiles[0]
  const oldThreeFingerGesture = parsed.threeFingerGesture
  const threeFingerUp = profile.mappings.find(
    (item) => item.fingers === 3 && item.direction === 'up'
  )
  if (threeFingerUp) {
    if (oldThreeFingerGesture === 'Switch apps') {
      threeFingerUp.action = keyboard(0x04, 0x2b)
    } else if (oldThreeFingerGesture === 'Nothing') {
      threeFingerUp.enabled = false
    }
  }

  const oldFourFingerGesture = parsed.fourFingerGesture
  const fourFingerMappings = profile.mappings.filter(
    (item) => item.fingers === 4
  )
  if (oldFourFingerGesture === 'Nothing') {
    fourFingerMappings.forEach((item) => {
      item.enabled = false
    })
  } else if (oldFourFingerGesture === 'Task View') {
    fourFingerMappings.forEach((item) => {
      item.enabled = false
    })
    const up = fourFingerMappings.find((item) => item.direction === 'up')
    if (up) { up.enabled = true; up.action = keyboard(0x08, 0x2b) }
  }

  if (typeof parsed.pointerSpeed === 'number') {
    settings.pointerSpeed = Math.min(10, Math.max(1, parsed.pointerSpeed))
  }
  if (typeof parsed.tapToClick === 'boolean') {
    profile.tapToClick = parsed.tapToClick
  }
  if (typeof parsed.naturalScrolling === 'boolean') {
    profile.naturalScrolling = parsed.naturalScrolling
  }
  return settings
}

export function loadSettings(): TrackpadSettings {
  try {
    const saved = localStorage.getItem(STORAGE_KEY)
    if (!saved) return defaultSettings()

    const parsed: unknown = JSON.parse(saved)
    if (!isRecord(parsed)) return defaultSettings()
    if (!Array.isArray(parsed.gestureProfiles)) {
      return migrateLegacySettings(parsed)
    }

    const profiles = parsed.gestureProfiles.filter(isGestureProfile)
    if (
      profiles.length === 0 ||
      typeof parsed.activeGestureProfileId !== 'string'
    ) {
      return defaultSettings()
    }

    const activeProfileExists = profiles.some(
      (profile) => profile.id === parsed.activeGestureProfileId
    )
    return {
      pointerSpeed:
        typeof parsed.pointerSpeed === 'number'
          ? Math.min(10, Math.max(1, parsed.pointerSpeed))
          : DEFAULT_SETTINGS.pointerSpeed,
      gestureProfiles: profiles,
      activeGestureProfileId: activeProfileExists
        ? parsed.activeGestureProfileId
        : profiles[0].id,
    }
  } catch {
    return defaultSettings()
  }
}

export function saveSettings(settings: TrackpadSettings): void {
  localStorage.setItem(STORAGE_KEY, JSON.stringify(settings))
}
