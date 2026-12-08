
const TRACKPAD_NAME_PREFIX = 'ESP32_Trackpad'

const OPTIONAL_SERVICES: BluetoothServiceUUID[] = [
  'battery_service',
  'device_information',
]

/**
 * Check whether the browser supports Web Bluetooth.
 */
export function isBluetoothAvailable(): boolean {
  return (
    typeof navigator !== 'undefined' &&
    'bluetooth' in navigator
  )
}

/**
 * Search for and connect to the ESP32-S3.
 */
export async function connectToTrackpad(): Promise<BluetoothDevice> {
  if (!isBluetoothAvailable()) {
    throw new Error(
      'Web Bluetooth is not supported. Use Chrome or Edge.'
    )
  }

  const device = await navigator.bluetooth.requestDevice({
    filters: [
      {
        namePrefix: TRACKPAD_NAME_PREFIX,
      },
    ],
    optionalServices: OPTIONAL_SERVICES,
  })

  if (!device.gatt) {
    throw new Error('The device does not support GATT.')
  }

  await device.gatt.connect()

  return device
}

/**
 * Disconnect from the ESP32-S3.
 */
export function disconnectTrackpad(
  device: BluetoothDevice | null
): void {
  if (device?.gatt?.connected) {
    device.gatt.disconnect()
  }
}

/**
 * Check whether the ESP32-S3 is connected.
 */
export function isTrackpadConnected(
  device: BluetoothDevice | null
): boolean {
  return device?.gatt?.connected ?? false
}

/**
 * Listen for unexpected disconnections.
 */
export function onTrackpadDisconnect(
  device: BluetoothDevice,
  callback: () => void
): () => void {
  device.addEventListener('gattserverdisconnected', callback)

  return () => {
    device.removeEventListener('gattserverdisconnected', callback)
  }
}
