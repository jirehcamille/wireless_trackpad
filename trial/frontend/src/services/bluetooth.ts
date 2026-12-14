import type { BatteryInfo } from '../types/device'

const TRACKPAD_NAME_PREFIX = 'ESP32_Trackpad'

export const TRACKPAD_SERVICE_UUID =
  '12345678-1234-1234-1234-1234567890ab'
export const TRACKPAD_STATUS_UUID =
  '12345678-1234-1234-1234-1234567890ac'
export const TRACKPAD_SENSITIVITY_UUID =
  '12345678-1234-1234-1234-1234567890ad'

export const MIN_SENSITIVITY = 0.5
export const MAX_SENSITIVITY = 3.0

const OPTIONAL_SERVICES: BluetoothServiceUUID[] = [
  'battery_service',
  'device_information',
  TRACKPAD_SERVICE_UUID,
]

export interface TrackpadGattSession {
  device: BluetoothDevice
  status: string
  sensitivity: number
  battery: BatteryInfo
  batteryError: string | null
  sensitivityCharacteristic: BluetoothRemoteGATTCharacteristic
  batteryCharacteristic: BluetoothRemoteGATTCharacteristic | null
}

/**
 * Check whether the browser supports Web Bluetooth.
 */
export function isBluetoothAvailable(): boolean {
  return (
    typeof navigator !== 'undefined' &&
    'bluetooth' in navigator
  )
}

export function pointerSpeedLevelToSensitivity(level: number): number {
  if (!Number.isFinite(level)) {
    throw new Error('Pointer speed must be a finite number.')
  }

  const clampedLevel = Math.min(10, Math.max(1, Math.round(level)))
  const sensitivity =
    MIN_SENSITIVITY +
    ((clampedLevel - 1) / 9) * (MAX_SENSITIVITY - MIN_SENSITIVITY)

  return Number(sensitivity.toFixed(3))
}

export function sensitivityToPointerSpeedLevel(
  sensitivity: number
): number {
  validateSensitivity(sensitivity)

  return Math.round(
    1 +
      ((sensitivity - MIN_SENSITIVITY) /
        (MAX_SENSITIVITY - MIN_SENSITIVITY)) *
        9
  )
}

export function validateSensitivity(sensitivity: number): void {
  if (
    !Number.isFinite(sensitivity) ||
    sensitivity < MIN_SENSITIVITY ||
    sensitivity > MAX_SENSITIVITY
  ) {
    throw new Error(
      `Sensitivity must be between ${MIN_SENSITIVITY} and ${MAX_SENSITIVITY}.`
    )
  }
}

function decodeText(value: DataView, name: string): string {
  const decoded = new TextDecoder('utf-8', { fatal: true }).decode(value)

  if (!decoded) {
    throw new Error(`${name} characteristic returned an empty value.`)
  }

  return decoded
}

function decodeSensitivity(value: DataView): number {
  const text = decodeText(value, 'Sensitivity')

  if (!/^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?$/.test(text)) {
    throw new Error('Sensitivity characteristic returned an invalid number.')
  }

  const sensitivity = Number(text)
  validateSensitivity(sensitivity)
  return sensitivity
}

export function parseBatteryLevel(value: DataView): number {
  if (value.byteLength < 1) {
    throw new Error('Battery Level characteristic returned no data.')
  }

  const percentage = value.getUint8(0)
  if (percentage > 100) {
    throw new Error('Battery Level characteristic returned a value over 100%.')
  }

  return percentage
}

function errorMessage(error: unknown): string {
  return error instanceof Error ? error.message : 'Unknown GATT error.'
}

function throwIfAborted(signal?: AbortSignal): void {
  if (signal?.aborted) {
    throw new DOMException(
      'The Bluetooth connection attempt was cancelled.',
      'AbortError'
    )
  }
}

/**
 * Select, connect to, and read the Trackpad GATT characteristics.
 */
export async function connectToTrackpad(
  signal?: AbortSignal
): Promise<TrackpadGattSession> {
  if (!isBluetoothAvailable()) {
    throw new Error(
      'Web Bluetooth is not supported. Use Chrome or Edge.'
    )
  }

  throwIfAborted(signal)
  const device = await navigator.bluetooth.requestDevice({
    filters: [{ namePrefix: TRACKPAD_NAME_PREFIX }],
    optionalServices: OPTIONAL_SERVICES,
  })
  throwIfAborted(signal)

  const gatt = device.gatt
  if (!gatt) {
    throw new Error('The device does not support GATT.')
  }

  const disconnectOnAbort = () => gatt.disconnect()
  signal?.addEventListener('abort', disconnectOnAbort)

  try {
    throwIfAborted(signal)
    await gatt.connect()
    throwIfAborted(signal)

    const trackpadService =
      await gatt.getPrimaryService(TRACKPAD_SERVICE_UUID)
    throwIfAborted(signal)
    const statusCharacteristic =
      await trackpadService.getCharacteristic(TRACKPAD_STATUS_UUID)
    throwIfAborted(signal)
    const sensitivityCharacteristic =
      await trackpadService.getCharacteristic(TRACKPAD_SENSITIVITY_UUID)
    throwIfAborted(signal)

    const [statusValue, sensitivityValue] = await Promise.all([
      statusCharacteristic.readValue(),
      sensitivityCharacteristic.readValue(),
    ])
    throwIfAborted(signal)

    const status = decodeText(statusValue, 'Status')
    const sensitivity = decodeSensitivity(sensitivityValue)
    const battery: BatteryInfo = {
      percentage: null,
      charging: null,
    }

    let batteryError: string | null = null
    let batteryCharacteristic: BluetoothRemoteGATTCharacteristic | null = null

    try {
      const batteryService = await gatt.getPrimaryService('battery_service')
      batteryCharacteristic =
        await batteryService.getCharacteristic('battery_level')
      throwIfAborted(signal)
      const batteryValue = await batteryCharacteristic.readValue()
      throwIfAborted(signal)
      battery.percentage = parseBatteryLevel(batteryValue)
    } catch (error) {
      throwIfAborted(signal)
      batteryError = `Unable to read Battery Level: ${errorMessage(error)}`
    }

    throwIfAborted(signal)
    return {
      device,
      status,
      sensitivity,
      battery,
      batteryError,
      sensitivityCharacteristic,
      batteryCharacteristic,
    }
  } catch (error) {
    if (gatt.connected) {
      gatt.disconnect()
    }

    throwIfAborted(signal)
    throw error
  } finally {
    signal?.removeEventListener('abort', disconnectOnAbort)
  }
}

export async function writeSensitivity(
  characteristic: BluetoothRemoteGATTCharacteristic,
  sensitivity: number
): Promise<void> {
  validateSensitivity(sensitivity)

  const encoded = new TextEncoder().encode(sensitivity.toFixed(3))
  await characteristic.writeValue(encoded)
}

/**
 * Disconnect from the ESP32.
 */
export function disconnectTrackpad(device: BluetoothDevice | null): void {
  if (device?.gatt?.connected) {
    device.gatt.disconnect()
  }
}

/**
 * Check whether the ESP32 is connected.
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
