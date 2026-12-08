
import type { TrackpadDevice } from '../types/device'
import {
  connectToTrackpad,
  disconnectTrackpad,
  isTrackpadConnected,
  onTrackpadDisconnect,
} from './bluetooth'

let connectedDevice: BluetoothDevice | null = null
let removeDisconnectListener: (() => void) | null = null

export async function connectDevice(): Promise<TrackpadDevice> {
  const device = await connectToTrackpad()

  connectedDevice = device

  removeDisconnectListener?.()
  removeDisconnectListener = onTrackpadDisconnect(device, () => {
    connectedDevice = null
    removeDisconnectListener = null
  })

  return {
    name: device.name ?? 'Unknown Trackpad',
    id: device.id,
    connectionStatus: 'connected',
  }
}

export function disconnectDevice(): void {
  if (!connectedDevice) return

  removeDisconnectListener?.()
  removeDisconnectListener = null

  disconnectTrackpad(connectedDevice)
  connectedDevice = null
}

export function getConnectedDevice(): BluetoothDevice | null {
  return connectedDevice
}

export function isDeviceConnected(): boolean {
  return isTrackpadConnected(connectedDevice)
}
