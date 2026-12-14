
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
}

export interface BatteryInfo {
  percentage: number | null
  charging: boolean | null
}

export interface TrackpadSettings {
  pointerSpeed: number
  tapToClick: boolean
  naturalScrolling: boolean
  threeFingerGesture: string
  fourFingerGesture: string
}
