import type { BatteryInfo } from '../types/device'
import type { GestureCapabilities } from '../types/gestures'
import {
  decodeGestureCapabilities,
  decodeGestureConfigWriteResult,
  GESTURE_CAPABILITIES_UUID,
  GESTURE_CONFIGURATION_UUID,
} from './gestureProtocol'

const TRACKPAD_NAME_PREFIX = 'ESP32_Trackpad'

export const TRACKPAD_SERVICE_UUID =
  '12345678-1234-1234-1234-1234567890ab'
export const TRACKPAD_STATUS_UUID =
  '12345678-1234-1234-1234-1234567890ac'
export const TRACKPAD_SENSITIVITY_UUID =
  '12345678-1234-1234-1234-1234567890ad'

export const MIN_SENSITIVITY = 0.5
export const MAX_SENSITIVITY = 3.0
const GATT_SERVICE_DISCOVERY_TIMEOUT_MS = 10000
const GATT_DISCONNECT_TIMEOUT_MS = 5000
const pendingGattDisconnects = new Map<string, Promise<void>>()

export function logBluetoothDiagnostic(
  event: string,
  details: Record<string, unknown> = {}
): void {
  if (import.meta.env.DEV) {
    console.info(`[Trackpad BLE] ${event}`, details)
  }
}

export function logBluetoothDiagnosticError(
  event: string,
  error: unknown,
  details: Record<string, unknown> = {}
): void {
  if (import.meta.env.DEV) {
    console.error(`[Trackpad BLE] ${event}`, { ...details, error })
  }
}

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
  gestureConfigurationCharacteristic:
    | BluetoothRemoteGATTCharacteristic
    | null
  gestureCapabilitiesCharacteristic:
    | BluetoothRemoteGATTCharacteristic
    | null
  gestureCapabilities: GestureCapabilities | null
}

export type AuthorizedTrackpadLookup =
  | { status: 'unsupported' }
  | { status: 'not-found' }
  | { status: 'found'; device: BluetoothDevice }

export class TrackpadDiscoveryError extends Error {
  constructor() {
    super(
      'Manual discovery did not select a device. The picker may have been canceled or no compatible ESP32 was found.'
    )
    this.name = 'TrackpadDiscoveryError'
  }
}

/**
 * Check whether the browser supports Web Bluetooth.
 */
export function isBluetoothAvailable(): boolean {
  return (
    typeof navigator !== 'undefined' &&
    Boolean(navigator.bluetooth)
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

class GattServiceDiscoveryTimeoutError extends Error {
  constructor(serviceUuid: BluetoothServiceUUID) {
    super(
      `Timed out after ${GATT_SERVICE_DISCOVERY_TIMEOUT_MS / 1000} seconds discovering GATT service ${serviceUuid}.`
    )
    this.name = 'TimeoutError'
  }
}

async function getPrimaryServiceWithTimeout(
  gatt: BluetoothRemoteGATTServer,
  serviceUuid: BluetoothServiceUUID,
  deviceName: string
): Promise<BluetoothRemoteGATTService> {
  let timeoutId: ReturnType<typeof setTimeout> | undefined
  const startedAt = Date.now()
  logBluetoothDiagnostic('Starting bounded GATT service discovery', {
    deviceName,
    serviceUuid,
    timeoutMs: GATT_SERVICE_DISCOVERY_TIMEOUT_MS,
  })

  const servicePromise = gatt.getPrimaryService(serviceUuid)
  const timeoutPromise = new Promise<never>((_, reject) => {
    timeoutId = setTimeout(() => {
      reject(new GattServiceDiscoveryTimeoutError(serviceUuid))
    }, GATT_SERVICE_DISCOVERY_TIMEOUT_MS)
  })

  try {
    const service = await Promise.race([servicePromise, timeoutPromise])
    logBluetoothDiagnostic('Bounded GATT service discovery completed', {
      deviceName,
      serviceUuid,
      elapsedMs: Date.now() - startedAt,
    })
    return service
  } catch (error) {
    if (error instanceof GattServiceDiscoveryTimeoutError) {
      logBluetoothDiagnosticError('GATT service discovery timed out', error, {
        deviceName,
        serviceUuid,
        elapsedMs: Date.now() - startedAt,
      })
    }
    throw error
  } finally {
    if (timeoutId !== undefined) {
      clearTimeout(timeoutId)
    }
  }
}

async function initializeTrackpadConnection(
  device: BluetoothDevice,
  signal?: AbortSignal
): Promise<TrackpadGattSession> {
  const deviceName = device.name ?? 'Unknown Trackpad'
  let step = 'checking GATT server'
  logBluetoothDiagnostic('GATT setup started', { deviceName })
  throwIfAborted(signal)
  const gatt = device.gatt
  if (!gatt) {
    logBluetoothDiagnosticError(
      'GATT setup failed',
      new Error('The device does not support GATT.'),
      { deviceName, step }
    )
    throw new Error('The device does not support GATT.')
  }

  while (true) {
    const pendingDisconnect = pendingGattDisconnects.get(device.id)
    if (!pendingDisconnect) break

    logBluetoothDiagnostic('Waiting for previous GATT disconnect', {
      deviceName,
    })
    await pendingDisconnect
    throwIfAborted(signal)
  }

  if (gatt.connected) {
    logBluetoothDiagnostic(
      'Closing stale GATT connection before fresh service discovery',
      { deviceName }
    )
    await disconnectTrackpad(device)
    throwIfAborted(signal)
  }

  const disconnectOnAbort = () => {
    void disconnectTrackpad(device).catch((error: unknown) => {
      logBluetoothDiagnosticError(
        'GATT disconnect after cancellation failed',
        error,
        { deviceName }
      )
    })
  }
  const logSetupDisconnect = () =>
    logBluetoothDiagnostic('gattserverdisconnected during GATT setup', {
      deviceName,
      step,
      gattConnected: gatt.connected,
    })
  signal?.addEventListener('abort', disconnectOnAbort)
  device.addEventListener('gattserverdisconnected', logSetupDisconnect)

  try {
    throwIfAborted(signal)
    step = 'device.gatt.connect()'
    logBluetoothDiagnostic('GATT step started', { deviceName, step })
    await gatt.connect()
    logBluetoothDiagnostic('GATT step completed', {
      deviceName,
      step,
      gattConnected: gatt.connected,
    })
    throwIfAborted(signal)

    step = `getPrimaryService(${TRACKPAD_SERVICE_UUID})`
    logBluetoothDiagnostic('GATT step started', { deviceName, step })
    const trackpadService = await getPrimaryServiceWithTimeout(
      gatt,
      TRACKPAD_SERVICE_UUID,
      deviceName
    )
    logBluetoothDiagnostic('GATT step completed', { deviceName, step })
    throwIfAborted(signal)

    step = `getCharacteristic(${TRACKPAD_STATUS_UUID})`
    logBluetoothDiagnostic('GATT step started', { deviceName, step })
    const statusCharacteristic =
      await trackpadService.getCharacteristic(TRACKPAD_STATUS_UUID)
    logBluetoothDiagnostic('GATT step completed', { deviceName, step })
    throwIfAborted(signal)

    step = `getCharacteristic(${TRACKPAD_SENSITIVITY_UUID})`
    logBluetoothDiagnostic('GATT step started', { deviceName, step })
    const sensitivityCharacteristic =
      await trackpadService.getCharacteristic(TRACKPAD_SENSITIVITY_UUID)
    logBluetoothDiagnostic('GATT step completed', { deviceName, step })
    throwIfAborted(signal)

    let gestureConfigurationCharacteristic:
      | BluetoothRemoteGATTCharacteristic
      | null = null
    let gestureCapabilitiesCharacteristic:
      | BluetoothRemoteGATTCharacteristic
      | null = null
    let gestureCapabilities: GestureCapabilities | null = null
    try {
      gestureConfigurationCharacteristic =
        await trackpadService.getCharacteristic(
          GESTURE_CONFIGURATION_UUID
        )
      gestureCapabilitiesCharacteristic =
        await trackpadService.getCharacteristic(
          GESTURE_CAPABILITIES_UUID
        )
      const capabilitiesValue =
        await gestureCapabilitiesCharacteristic.readValue()
      gestureCapabilities = decodeGestureCapabilities(capabilitiesValue)
      logBluetoothDiagnostic('Gesture configuration extension discovered', {
        deviceName,
        driverMaximumPoints: gestureCapabilities.driverMaximumPoints,
        maximumObservedPoints: gestureCapabilities.maximumObservedPoints,
      })
    } catch (error) {
      if (!(error instanceof DOMException && error.name === 'NotFoundError')) {
        throw error
      }
      gestureConfigurationCharacteristic = null
      gestureCapabilitiesCharacteristic = null
      logBluetoothDiagnostic(
        'Firmware does not expose the gesture configuration extension',
        { deviceName }
      )
    }

    step = 'read status and sensitivity characteristics'
    logBluetoothDiagnostic('GATT step started', { deviceName, step })
    const [statusValue, sensitivityValue] = await Promise.all([
      statusCharacteristic.readValue(),
      sensitivityCharacteristic.readValue(),
    ])
    logBluetoothDiagnostic('GATT step completed', { deviceName, step })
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
      step = 'getPrimaryService(battery_service)'
      logBluetoothDiagnostic('Optional battery GATT step started', {
        deviceName,
        step,
      })
      const batteryService = await gatt.getPrimaryService('battery_service')
      step = 'getCharacteristic(battery_level)'
      batteryCharacteristic =
        await batteryService.getCharacteristic('battery_level')
      throwIfAborted(signal)
      step = 'read battery_level'
      const batteryValue = await batteryCharacteristic.readValue()
      throwIfAborted(signal)
      battery.percentage = parseBatteryLevel(batteryValue)
      logBluetoothDiagnostic('Optional battery GATT setup completed', {
        deviceName,
      })
    } catch (error) {
      throwIfAborted(signal)
      batteryError = `Unable to read Battery Level: ${errorMessage(error)}`
      logBluetoothDiagnosticError(
        'Optional battery GATT setup failed; continuing without battery data',
        error,
        { deviceName, step }
      )
    }

    throwIfAborted(signal)
    logBluetoothDiagnostic('GATT service and characteristic setup completed', {
      deviceName,
      gattConnected: gatt.connected,
    })
    return {
      device,
      status,
      sensitivity,
      battery,
      batteryError,
      sensitivityCharacteristic,
      batteryCharacteristic,
      gestureConfigurationCharacteristic,
      gestureCapabilitiesCharacteristic,
      gestureCapabilities,
    }
  } catch (error) {
    logBluetoothDiagnosticError('GATT setup failed', error, {
      deviceName,
      step,
      gattConnected: gatt.connected,
      aborted: signal?.aborted ?? false,
    })
    try {
      logBluetoothDiagnostic('Disconnecting GATT after setup failure', {
        deviceName,
        step,
      })
      await disconnectTrackpad(device)
    } catch (disconnectError) {
      logBluetoothDiagnosticError(
        'Unable to confirm GATT disconnect after setup failure',
        disconnectError,
        { deviceName, step }
      )
    }

    throwIfAborted(signal)
    throw error
  } finally {
    signal?.removeEventListener('abort', disconnectOnAbort)
    device.removeEventListener(
      'gattserverdisconnected',
      logSetupDisconnect
    )
  }
}

/**
 * Find a previously authorized ESP32 without prompting for device selection.
 */
export async function getPreviouslyAuthorizedTrackpad(): Promise<
  AuthorizedTrackpadLookup
> {
  if (!isBluetoothAvailable()) {
    logBluetoothDiagnostic('Previously authorized lookup unsupported')
    return { status: 'unsupported' }
  }

  const bluetooth = navigator.bluetooth
  if (typeof bluetooth.getDevices !== 'function') {
    logBluetoothDiagnostic('Previously authorized lookup unsupported')
    return { status: 'unsupported' }
  }

  logBluetoothDiagnostic('Looking up previously authorized devices', {
    origin: window.location.origin,
  })
  let devices: BluetoothDevice[]
  try {
    devices = await bluetooth.getDevices()
  } catch (error) {
    logBluetoothDiagnosticError(
      'Previously authorized device lookup failed',
      error
    )
    throw error
  }
  const device = devices.find((candidate) =>
    candidate.name?.startsWith(TRACKPAD_NAME_PREFIX)
  )

  logBluetoothDiagnostic(
    device
      ? 'Previously authorized trackpad found'
      : 'No previously authorized trackpad found',
    {
      authorizedDeviceCount: devices.length,
      deviceName: device?.name,
      origin: window.location.origin,
    }
  )
  return device ? { status: 'found', device } : { status: 'not-found' }
}

/**
 * Select, connect to, and read the Trackpad GATT characteristics.
 */
export async function connectToTrackpad(
  signal?: AbortSignal,
  onDeviceSelected?: (device: BluetoothDevice) => void
): Promise<TrackpadGattSession> {
  if (!isBluetoothAvailable()) {
    throw new Error(
      'Web Bluetooth is not supported. Use Chrome or Edge.'
    )
  }

  throwIfAborted(signal)
  let device: BluetoothDevice
  try {
    logBluetoothDiagnostic('Opening manual Bluetooth device picker', {
      namePrefix: TRACKPAD_NAME_PREFIX,
      serviceFilter: TRACKPAD_SERVICE_UUID,
      optionalServices: OPTIONAL_SERVICES,
    })
    device = await navigator.bluetooth.requestDevice({
      filters: [
        { namePrefix: TRACKPAD_NAME_PREFIX },
        { services: [TRACKPAD_SERVICE_UUID] },
      ],
      optionalServices: OPTIONAL_SERVICES,
    })
  } catch (error) {
    logBluetoothDiagnosticError('Manual Bluetooth device picker failed', error)
    if (error instanceof DOMException && error.name === 'NotFoundError') {
      throw new TrackpadDiscoveryError()
    }

    throw error
  }

  logBluetoothDiagnostic('Manual Bluetooth device selected', {
    deviceName: device.name ?? 'Unknown Trackpad',
    origin: window.location.origin,
  })
  onDeviceSelected?.(device)
  throwIfAborted(signal)
  return initializeTrackpadConnection(device, signal)
}

type AdvertisementDevice = BluetoothDevice & {
  watchAdvertisements?: (options?: { signal?: AbortSignal }) => Promise<void>
}

async function rediscoverAuthorizedDevice(
  device: BluetoothDevice,
  signal?: AbortSignal
): Promise<void> {
  throwIfAborted(signal)
  const target = device as AdvertisementDevice
  if (typeof target.watchAdvertisements !== 'function') {
    logBluetoothDiagnostic('Advertisement watching unsupported; trying direct GATT')
    return
  }

  const controller = new AbortController()
  let timeout: ReturnType<typeof setTimeout> | undefined
  let onAdvertisement: () => void = () => undefined
  let onAbort: () => void = () => undefined
  try {
    await new Promise<void>((resolve, reject) => {
      onAdvertisement = () => resolve()
      onAbort = () => reject(new DOMException('Reconnect cancelled', 'AbortError'))
      device.addEventListener('advertisementreceived', onAdvertisement)
      signal?.addEventListener('abort', onAbort, { once: true })
      timeout = setTimeout(() => reject(new Error('Advertisement wait timed out')), 5000)
      if (signal?.aborted) {
        onAbort()
        return
      }
      void target.watchAdvertisements!({ signal: controller.signal }).catch(reject)
    })
    logBluetoothDiagnostic('Authorized trackpad advertisement received')
  } catch (error) {
    throwIfAborted(signal)
    logBluetoothDiagnostic('Advertisement rediscovery unavailable; trying direct GATT', {
      error: errorMessage(error),
    })
  } finally {
    if (timeout !== undefined) clearTimeout(timeout)
    device.removeEventListener('advertisementreceived', onAdvertisement)
    signal?.removeEventListener('abort', onAbort)
    controller.abort()
  }
}

/**
 * Reconnect to an already authorized device using the shared GATT setup.
 */
export async function reconnectToTrackpad(
  device: BluetoothDevice,
  signal?: AbortSignal
): Promise<TrackpadGattSession> {
  if (!isBluetoothAvailable()) {
    throw new Error(
      'Web Bluetooth is not supported. Use Chrome or Edge.'
    )
  }

  logBluetoothDiagnostic('Reconnecting to authorized Bluetooth device', {
    deviceName: device.name ?? 'Unknown Trackpad',
  })
  await rediscoverAuthorizedDevice(device, signal)
  try {
    return await initializeTrackpadConnection(device, signal)
  } catch (error) {
    throwIfAborted(signal)
    if (!(error instanceof DOMException && error.name === 'NetworkError')) {
      throw error
    }
    logBluetoothDiagnostic('Automatic GATT network failure; retrying once', {
      error: errorMessage(error),
    })
    await rediscoverAuthorizedDevice(device, signal)
    throwIfAborted(signal)
    return initializeTrackpadConnection(device, signal)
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

export async function writeGestureConfiguration(
  characteristic: BluetoothRemoteGATTCharacteristic,
  encodedConfiguration: Uint8Array
): Promise<number> {
  if (encodedConfiguration.byteLength > 512) {
    throw new Error('Gesture configuration exceeds the GATT value limit.')
  }
  const payload = new Uint8Array(
    new ArrayBuffer(encodedConfiguration.byteLength)
  )
  payload.set(encodedConfiguration)
  await characteristic.writeValue(payload)
  return decodeGestureConfigWriteResult(await characteristic.readValue())
}

/**
 * Disconnect from the ESP32.
 */
export function disconnectTrackpad(
  device: BluetoothDevice | null
): Promise<void> {
  if (!device) return Promise.resolve()
  const pendingDisconnect = pendingGattDisconnects.get(device.id)
  if (pendingDisconnect) return pendingDisconnect

  const gatt = device.gatt
  if (!gatt?.connected) return Promise.resolve()

  logBluetoothDiagnostic('Requesting GATT disconnect', {
    deviceName: device.name ?? 'Unknown Trackpad',
  })

  let resolvePending: () => void = () => undefined
  let rejectPending: (error: unknown) => void = () => undefined
  const pending = new Promise<void>((resolve, reject) => {
    resolvePending = resolve
    rejectPending = reject
  })

  let timeoutId: ReturnType<typeof setTimeout> | null = null
  let settled = false
  const cleanup = () => {
    if (timeoutId !== null) {
      clearTimeout(timeoutId)
      timeoutId = null
    }
    device.removeEventListener(
      'gattserverdisconnected',
      handleDisconnected
    )
  }
  const handleDisconnected = () => {
    if (settled) return
    settled = true
    cleanup()
    logBluetoothDiagnostic('GATT disconnect completed', {
      deviceName: device.name ?? 'Unknown Trackpad',
    })
    resolvePending()
  }
  const failDisconnect = (error: unknown) => {
    if (settled) return
    settled = true
    cleanup()
    rejectPending(error)
  }

  const disconnectPromise = pending.finally(() => {
    if (pendingGattDisconnects.get(device.id) === disconnectPromise) {
      pendingGattDisconnects.delete(device.id)
    }
  })

  try {
    device.addEventListener(
      'gattserverdisconnected',
      handleDisconnected,
      { once: true }
    )
    pendingGattDisconnects.set(device.id, disconnectPromise)
    timeoutId = setTimeout(() => {
      failDisconnect(
        new Error(
          `Timed out after ${GATT_DISCONNECT_TIMEOUT_MS / 1000} seconds waiting for the GATT disconnect to complete.`
        )
      )
    }, GATT_DISCONNECT_TIMEOUT_MS)
    gatt.disconnect()
  } catch (error) {
    failDisconnect(error)
  }

  return disconnectPromise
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
  logBluetoothDiagnostic('Installing GATT disconnect listener', {
    deviceName: device.name ?? 'Unknown Trackpad',
  })
  device.addEventListener('gattserverdisconnected', callback)

  return () => {
    logBluetoothDiagnostic('Removing GATT disconnect listener', {
      deviceName: device.name ?? 'Unknown Trackpad',
    })
    device.removeEventListener('gattserverdisconnected', callback)
  }
}
