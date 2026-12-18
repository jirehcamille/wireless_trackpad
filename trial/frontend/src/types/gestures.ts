export type FingerCount = 1 | 2 | 3 | 4 | 5

export type GestureType =
  | 'swipe'
  | 'tap'
  | 'double-tap'
  | 'long-press'
  | 'hold'
  | 'release'
  | 'pinch-in'
  | 'pinch-out'

export type GestureDirection = 'up' | 'down' | 'left' | 'right'

export type TrackpadAction =
  | 'toggle-scrolling'
  | 'sensitivity-up'
  | 'sensitivity-down'
  | 'toggle-gestures'
  | 'toggle-natural-scrolling'
  | 'toggle-tap-to-click'
  | 'set-sensitivity'
  | 'left-click'
  | 'right-click'
  | 'double-click'

export type GestureAction =
  | { kind: 'disabled' }
  | {
      kind: 'keyboard'
      modifiers: number
      keyCode: number
    }
  | { kind: 'consumer'; usageCode: number }
  | {
      kind: 'trackpad'
      operation: TrackpadAction
      value?: number
    }

export interface GestureMapping {
  id: string
  enabled: boolean
  fingers: FingerCount
  type: GestureType
  direction: GestureDirection | null
  action: GestureAction
}

export interface GestureCategories {
  swipes: boolean
  taps: boolean
  holds: boolean
  pinches: boolean
}

export interface GestureProfile {
  id: string
  name: string
  enabled: boolean
  scrollingEnabled: boolean
  naturalScrolling: boolean
  tapToClick: boolean
  categories: GestureCategories
  swipeThreshold: number
  pinchThreshold: number
  holdDurationMs: number
  doubleTapWindowMs: number
  mappings: GestureMapping[]
}

export interface GestureCapabilities {
  protocolVersion: number
  driverMaximumPoints: number
  observedFingerMask: number
  maximumObservedPoints: number
  activeFlags: number
  configurationGeneration: number
}

export interface GestureConfigWriteResult {
  status: 'written' | 'unsupported'
  generation?: number
}
