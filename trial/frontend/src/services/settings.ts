
import type { TrackpadSettings } from '../types/device'

const STORAGE_KEY = 'wireless-trackpad-settings'

export const DEFAULT_SETTINGS: TrackpadSettings = {
  pointerSpeed: 5,
  tapToClick: true,
  naturalScrolling: true,
  threeFingerGesture: 'Task View',
  fourFingerGesture: 'Switch desktops',
}

export function loadSettings(): TrackpadSettings {
  try {
    const saved = localStorage.getItem(STORAGE_KEY)

    if (!saved) {
      return { ...DEFAULT_SETTINGS }
    }

    return {
      ...DEFAULT_SETTINGS,
      ...JSON.parse(saved),
    }
  } catch {
    return { ...DEFAULT_SETTINGS }
  }
}

export function saveSettings(
  settings: TrackpadSettings
): void {
  localStorage.setItem(
    STORAGE_KEY,
    JSON.stringify(settings)
  )
}
