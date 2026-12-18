
import type {
  GestureCapabilities,
  GestureProfile,
} from './gestures'

export type ConnectionStatus =
  | 'disconnected'
  | 'connecting'
  | 'connected'
  | 'error'

export interface TrackpadDevice {
  name: string
  id: string
  connectionStatus: ConnectionStatus
  status: string
  sensitivity: number
  battery: BatteryInfo
  batteryError: string | null
  gestureCapabilities: GestureCapabilities | null
  gestureCapabilitiesError: string | null
  gestureConfigurationSupported: boolean
}

export interface BatteryInfo {
  percentage: number | null
  charging: boolean | null
}

export interface TrackpadSettings {
  pointerSpeed: number
  gestureProfiles: GestureProfile[]
  activeGestureProfileId: string
}
