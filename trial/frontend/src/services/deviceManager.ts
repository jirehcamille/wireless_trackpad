
import type { TrackpadDevice } from '../types/device'
import {
  connectToTrackpad,
  disconnectTrackpad,
  getPreviouslyAuthorizedTrackpad,
  isTrackpadConnected,
  logBluetoothDiagnostic,
  logBluetoothDiagnosticError,
  onTrackpadDisconnect,
  parseBatteryLevel,
  reconnectToTrackpad,
  validateSensitivity,
  writeGestureConfiguration,
  writeSensitivity,
} from './bluetooth'

import type { TrackpadGattSession } from './bluetooth'
import type { GestureConfigWriteResult, GestureProfile } from '../types/gestures'
import { decodeGestureCapabilities, decodeGestureConfiguration } from './gestureProtocol'

export type TrackpadDisconnectReason = 'intentional' | 'unexpected'
export type TrackpadReconnectResult =
  | { status: 'connected'; device: TrackpadDevice }
  | { status: 'unsupported' }
  | { status: 'not-found' }

type DeviceUpdateListener = (
  device: TrackpadDevice | null,
  disconnectReason?: TrackpadDisconnectReason
) => void

interface SensitivityWriteRequest {
  session: TrackpadGattSession
  sensitivity: number
  promise: Promise<void>
  resolve: () => void
  reject: (error: unknown) => void
}

let connectedSession: TrackpadGattSession | null = null
let currentDevice: TrackpadDevice | null = null
let rememberedDevice: BluetoothDevice | null = null
let removeDisconnectListener: (() => void) | null = null
let removeBatteryListener: (() => void) | null = null
let removeGestureCapabilitiesListener: (() => void) | null = null
let connectPromise: Promise<TrackpadDevice | null> | null = null
let reconnectPromise: Promise<TrackpadReconnectResult> | null = null
let unexpectedReconnectPromise: Promise<TrackpadReconnectResult> | null = null
let connectAbortController: AbortController | null = null
let pendingSensitivityWrite: SensitivityWriteRequest | null = null
let inFlightSensitivityWrite: SensitivityWriteRequest | null = null
let sensitivityWriteRunner: Promise<void> | null = null
let sessionCleanupPromise: Promise<void> | null = null
let gestureConfigurationWritePromise: Promise<void> = Promise.resolve()

const deviceListeners = new Set<DeviceUpdateListener>()

function sameSensitivity(first: number, second: number): boolean {
  return Math.abs(first - second) < 0.0005
}

function publishDevice(
  device: TrackpadDevice | null,
  disconnectReason?: TrackpadDisconnectReason
): void {
  currentDevice = device
  logBluetoothDiagnostic('Manager publishing device update', {
    state: device?.connectionStatus ?? 'disconnected',
    deviceName: device?.name,
    disconnectReason,
    subscriberCount: deviceListeners.size,
  })
  deviceListeners.forEach((listener) =>
    listener(device, disconnectReason)
  )
}

function clearConnection(
  session: TrackpadGattSession,
  disconnectReason: TrackpadDisconnectReason
): void {
  if (connectedSession !== session) {
    logBluetoothDiagnostic('Ignoring cleanup for stale GATT session', {
      deviceName: session.device.name ?? 'Unknown Trackpad',
      disconnectReason,
    })
    return
  }

  logBluetoothDiagnostic('Clearing active GATT session', {
    deviceName: session.device.name ?? 'Unknown Trackpad',
    disconnectReason,
  })

  if (pendingSensitivityWrite) {
    pendingSensitivityWrite.reject(
      new Error('The trackpad disconnected before the write completed.')
    )
    pendingSensitivityWrite = null
  }
  inFlightSensitivityWrite?.reject(
    new Error('The trackpad disconnected before the write completed.')
  )

  removeDisconnectListener?.()
  removeDisconnectListener = null
  removeBatteryListener?.()
  removeBatteryListener = null
  removeGestureCapabilitiesListener?.()
  removeGestureCapabilitiesListener = null
  connectedSession = null
  publishDevice(null, disconnectReason)
}

async function waitForSensitivityWrites(): Promise<void> {
  const pendingWrites = sensitivityWriteRunner
  if (!pendingWrites) return

  logBluetoothDiagnostic('Waiting for previous sensitivity write to finish')
  await pendingWrites
}

async function waitForGestureConfigurationWrites(): Promise<void> {
  const pendingWrites = gestureConfigurationWritePromise
  await pendingWrites
}

async function waitForSessionCleanup(): Promise<void> {
  const pendingCleanup = sessionCleanupPromise
  if (!pendingCleanup) return

  logBluetoothDiagnostic('Waiting for previous GATT session cleanup')
  await pendingCleanup
}

function processSensitivityWrites(): Promise<void> {
  return (async () => {
    while (pendingSensitivityWrite) {
      const request = pendingSensitivityWrite
      pendingSensitivityWrite = null
      inFlightSensitivityWrite = request

      try {
        if (
          connectedSession !== request.session ||
          !isTrackpadConnected(request.session.device)
        ) {
          throw new Error(
            'The trackpad disconnected before the write completed.'
          )
        }

        if (
          currentDevice &&
          sameSensitivity(currentDevice.sensitivity, request.sensitivity)
        ) {
          request.resolve()
          continue
        }

        await writeSensitivity(
          request.session.sensitivityCharacteristic,
          request.sensitivity
        )

        if (
          connectedSession === request.session &&
          currentDevice &&
          isTrackpadConnected(request.session.device)
        ) {
          publishDevice({
            ...currentDevice,
            sensitivity: request.sensitivity,
          })
        }

        request.resolve()
      } catch (error) {
        request.reject(error)
      } finally {
        if (inFlightSensitivityWrite === request) {
          inFlightSensitivityWrite = null
        }
      }
    }
  })()
}

function startSensitivityWriteRunner(): void {
  if (sensitivityWriteRunner) return

  const runner = processSensitivityWrites()
  sensitivityWriteRunner = runner

  const finish = () => {
    if (sensitivityWriteRunner !== runner) return

    sensitivityWriteRunner = null
    if (pendingSensitivityWrite) {
      startSensitivityWriteRunner()
    }
  }

  void runner.then(finish, finish)
}

function enqueueSensitivityWrite(
  session: TrackpadGattSession,
  sensitivity: number
): SensitivityWriteRequest {
  let resolveRequest: () => void = () => undefined
  let rejectRequest: (error: unknown) => void = () => undefined
  const promise = new Promise<void>((resolve, reject) => {
    resolveRequest = resolve
    rejectRequest = reject
  })

  if (pendingSensitivityWrite) {
    pendingSensitivityWrite.resolve()
  }

  const request: SensitivityWriteRequest = {
    session,
    sensitivity,
    promise,
    resolve: resolveRequest,
    reject: rejectRequest,
  }

  pendingSensitivityWrite = request
  startSensitivityWriteRunner()
  return request
}

function createTrackpadDevice(
  session: TrackpadGattSession
): TrackpadDevice {
  return {
    name: session.device.name ?? 'Unknown Trackpad',
    id: session.device.id,
    connectionStatus: 'connected',
    status: session.status,
    sensitivity: session.sensitivity,
    battery: { ...session.battery },
    batteryError: session.batteryError,
    gestureCapabilities: session.gestureCapabilities,
    gestureCapabilitiesError: null,
    gestureConfigurationSupported:
      session.gestureConfigurationCharacteristic !== null,
  }
}

async function connectAndRead(
  signal: AbortSignal,
  device?: BluetoothDevice
): Promise<TrackpadDevice> {
  await waitForSessionCleanup()
  await waitForSensitivityWrites()
  await waitForGestureConfigurationWrites()
  logBluetoothDiagnostic('Manager connection setup started', {
    connectionType: device ? 'authorized reconnect' : 'manual discovery',
    deviceName: device?.name,
  })
  const session = device
    ? await reconnectToTrackpad(device, signal)
    : await connectToTrackpad(signal, (selectedDevice) => {
        rememberedDevice = selectedDevice
        logBluetoothDiagnostic(
          'Manager retained selected BluetoothDevice before GATT setup',
          {
            deviceName: selectedDevice.name,
            deviceId: selectedDevice.id,
          }
        )
      })
  logBluetoothDiagnostic('Bluetooth GATT setup returned to manager', {
    deviceName: session.device.name ?? 'Unknown Trackpad',
    gattConnected: isTrackpadConnected(session.device),
  })
  if (signal.aborted) {
    await disconnectTrackpad(session.device)
    throw new DOMException(
      'The Bluetooth connection attempt was cancelled.',
      'AbortError'
    )
  }

  if (!isTrackpadConnected(session.device)) {
    throw new Error('The Bluetooth connection closed during setup.')
  }

  rememberedDevice = session.device
  connectedSession = session
  removeDisconnectListener = onTrackpadDisconnect(
    session.device,
    () => {
      logBluetoothDiagnostic('gattserverdisconnected event received', {
        deviceName: session.device.name ?? 'Unknown Trackpad',
        isCurrentSession: connectedSession === session,
      })
      clearConnection(session, 'unexpected')
    }
  )
  const batteryCharacteristic = session.batteryCharacteristic
  if (batteryCharacteristic) {
    const handleBatteryChange = () => {
      if (connectedSession !== session) return

      const device = currentDevice
      if (!device) return

      const value = batteryCharacteristic.value
      if (!value) {
        publishDevice({
          ...device,
          batteryError: 'Battery notification contained no value.',
        })
        return
      }

      try {
        publishDevice({
          ...device,
          battery: {
            percentage: parseBatteryLevel(value),
            charging: null,
          },
          batteryError: null,
        })
      } catch (error) {
        publishDevice({
          ...device,
          batteryError:
            error instanceof Error
              ? error.message
              : 'Unable to parse the Battery Level notification.',
        })
      }
    }

    batteryCharacteristic.addEventListener(
      'characteristicvaluechanged',
      handleBatteryChange
    )
    removeBatteryListener = () => {
      batteryCharacteristic.removeEventListener(
        'characteristicvaluechanged',
        handleBatteryChange
      )
    }

    try {
      logBluetoothDiagnostic('Starting battery notifications', {
        deviceName: session.device.name ?? 'Unknown Trackpad',
      })
      await batteryCharacteristic.startNotifications()
      logBluetoothDiagnostic('Battery notifications started', {
        deviceName: session.device.name ?? 'Unknown Trackpad',
        gattConnected: isTrackpadConnected(session.device),
      })
    } catch (error) {
      if (signal.aborted) {
        throw new DOMException(
          'The Bluetooth connection attempt was cancelled.',
          'AbortError'
        )
      }

      logBluetoothDiagnosticError(
        'Battery notifications failed; preserving GATT session',
        error,
        { deviceName: session.device.name ?? 'Unknown Trackpad' }
      )
      if (connectedSession === session && currentDevice) {
        publishDevice({
          ...currentDevice,
          batteryError:
            `Battery notifications unavailable: ${
              error instanceof Error
                ? error.message
                : 'Unknown GATT error.'
            }`,
        })
      }
    }
  }

  const capabilitiesCharacteristic =
    session.gestureCapabilitiesCharacteristic
  if (capabilitiesCharacteristic) {
    const handleCapabilitiesChange = () => {
      if (connectedSession !== session) return
      const current = currentDevice
      if (!current) return

      const value = capabilitiesCharacteristic.value
      if (!value) {
        publishDevice({
          ...current,
          gestureCapabilitiesError:
            'Gesture capability notification contained no value.',
        })
        return
      }

      try {
        publishDevice({
          ...current,
          gestureCapabilities: decodeGestureCapabilities(value),
          gestureCapabilitiesError: null,
        })
      } catch (error) {
        const message =
          error instanceof Error
            ? error.message
            : 'Unable to parse gesture capabilities.'
        logBluetoothDiagnosticError(
          'Gesture capability notification was invalid',
          error,
          { deviceName: session.device.name ?? 'Unknown Trackpad' }
        )
        publishDevice({
          ...current,
          gestureCapabilitiesError: message,
        })
      }
    }

    capabilitiesCharacteristic.addEventListener(
      'characteristicvaluechanged',
      handleCapabilitiesChange
    )
    removeGestureCapabilitiesListener = () => {
      capabilitiesCharacteristic.removeEventListener(
        'characteristicvaluechanged',
        handleCapabilitiesChange
      )
    }

    try {
      await capabilitiesCharacteristic.startNotifications()
    } catch (error) {
      if (signal.aborted) {
        throw new DOMException(
          'The Bluetooth connection attempt was cancelled.',
          'AbortError'
        )
      }
      logBluetoothDiagnosticError(
        'Gesture capability notifications unavailable; preserving GATT session',
        error,
        { deviceName: session.device.name ?? 'Unknown Trackpad' }
      )
      if (connectedSession === session && currentDevice) {
        publishDevice({
          ...currentDevice,
          gestureCapabilitiesError:
            `Live gesture hardware updates unavailable: ${
              error instanceof Error ? error.message : 'Unknown GATT error.'
            }`,
        })
      }
    }
  }

  if (connectedSession === session && !currentDevice) {
    publishDevice(createTrackpadDevice(session))
    logBluetoothDiagnostic('Manager accepted GATT session', {
      deviceName: session.device.name ?? 'Unknown Trackpad',
      gattConnected: isTrackpadConnected(session.device),
    })
  }

  if (
    signal.aborted ||
    connectedSession !== session ||
    !currentDevice ||
    !isTrackpadConnected(session.device)
  ) {
    logBluetoothDiagnostic('GATT session failed final setup validation', {
      deviceName: session.device.name ?? 'Unknown Trackpad',
      aborted: signal.aborted,
      isCurrentSession: connectedSession === session,
      hasCurrentDevice: currentDevice !== null,
      gattConnected: isTrackpadConnected(session.device),
    })
    clearConnection(session, signal.aborted ? 'intentional' : 'unexpected')
    await disconnectTrackpad(session.device)
    if (signal.aborted) {
      throw new DOMException(
        'The Bluetooth connection attempt was cancelled.',
        'AbortError'
      )
    }

    throw new Error('The Bluetooth connection closed during setup.')
  }

  logBluetoothDiagnostic('Manager connection setup completed', {
    deviceName: session.device.name ?? 'Unknown Trackpad',
    gattConnected: isTrackpadConnected(session.device),
  })
  return currentDevice
}

async function runConnection(
  connect: (signal: AbortSignal) => Promise<TrackpadDevice | null>
): Promise<TrackpadDevice | null> {
  if (connectPromise) {
    logBluetoothDiagnostic('Reusing in-progress connection promise')
    return connectPromise
  }

  if (
    connectedSession &&
    isTrackpadConnected(connectedSession.device) &&
    currentDevice
  ) {
    logBluetoothDiagnostic('Reusing established GATT session', {
      deviceName: connectedSession.device.name ?? 'Unknown Trackpad',
      gattConnected: isTrackpadConnected(connectedSession.device),
    })
    return currentDevice
  }

  if (connectedSession) {
    logBluetoothDiagnostic('Found stale GATT session before new attempt', {
      deviceName: connectedSession.device.name ?? 'Unknown Trackpad',
      gattConnected: isTrackpadConnected(connectedSession.device),
    })
    clearConnection(connectedSession, 'unexpected')
  }

  const abortController = new AbortController()
  connectAbortController = abortController
  logBluetoothDiagnostic('Starting manager connection promise')
  const pendingConnection = connect(abortController.signal)
  connectPromise = pendingConnection

  try {
    return await pendingConnection
  } catch (error) {
    logBluetoothDiagnosticError('Manager connection promise rejected', error)
    throw error
  } finally {
    if (connectPromise === pendingConnection) {
      connectPromise = null
      connectAbortController = null
      logBluetoothDiagnostic('Manager connection promise cleared')
    }
  }
}

export async function connectDevice(): Promise<TrackpadDevice> {
  logBluetoothDiagnostic('Manual connect requested')
  const device = await runConnection((signal) => connectAndRead(signal))
  if (device) return device

  return connectDevice()
}

/**
 * Reconnect to an authorized device without opening the Bluetooth picker.
 * Returns null when no previously authorized trackpad is available.
 */
export function reconnectDevice(): Promise<TrackpadReconnectResult> {
  if (reconnectPromise) {
    logBluetoothDiagnostic('Reusing in-progress reconnect promise')
    return reconnectPromise
  }

  let lookupStatus: 'unsupported' | 'not-found' | 'found' | null = null
  const pendingReconnect = runConnection(async (signal) => {
    if (rememberedDevice) {
      lookupStatus = 'found'
      logBluetoothDiagnostic('Reconnecting with in-memory BluetoothDevice', {
        deviceName: rememberedDevice.name,
      })
      return connectAndRead(signal, rememberedDevice)
    }

    const lookup = await getPreviouslyAuthorizedTrackpad()
    lookupStatus = lookup.status
    logBluetoothDiagnostic('Authorized-device lookup completed', {
      result: lookup.status,
    })
    if (lookup.status !== 'found') return null

    rememberedDevice = lookup.device
    return connectAndRead(signal, lookup.device)
  }).then((device): TrackpadReconnectResult => {
    if (device) return { status: 'connected', device }
    return lookupStatus === 'unsupported'
      ? { status: 'unsupported' }
      : { status: 'not-found' }
  })

  reconnectPromise = pendingReconnect
  const clearReconnectPromise = () => {
    if (reconnectPromise === pendingReconnect) {
      reconnectPromise = null
    }
  }
  void pendingReconnect.then(clearReconnectPromise, clearReconnectPromise)

  return pendingReconnect
}

export function reconnectAfterUnexpectedDisconnect(): Promise<TrackpadReconnectResult> {
  if (unexpectedReconnectPromise) {
    logBluetoothDiagnostic('Reusing in-progress unexpected reconnect promise')
    return unexpectedReconnectPromise
  }

  const pendingReconnect = (async (): Promise<TrackpadReconnectResult> => {
    const activeReconnect = reconnectPromise
    const activeConnection = connectPromise

    if (activeReconnect) {
      try {
        await activeReconnect
      } catch (error) {
        logBluetoothDiagnosticError(
          'Previous reconnect ended before disconnect recovery',
          error
        )
      }
    } else if (activeConnection) {
      try {
        await activeConnection
      } catch (error) {
        logBluetoothDiagnosticError(
          'Previous connection ended before disconnect recovery',
          error
        )
      }
    }

    if (
      connectedSession &&
      currentDevice &&
      isTrackpadConnected(connectedSession.device)
    ) {
      return { status: 'connected', device: currentDevice }
    }

    return reconnectDevice()
  })()

  unexpectedReconnectPromise = pendingReconnect
  const clearUnexpectedReconnectPromise = () => {
    if (unexpectedReconnectPromise === pendingReconnect) {
      unexpectedReconnectPromise = null
    }
  }
  void pendingReconnect.then(
    clearUnexpectedReconnectPromise,
    clearUnexpectedReconnectPromise
  )

  return pendingReconnect
}

export function hasReconnectableDevice(): boolean {
  return rememberedDevice !== null
}

export function subscribeToDeviceUpdates(
  listener: DeviceUpdateListener
): () => void {
  deviceListeners.add(listener)
  logBluetoothDiagnostic('Device update subscriber registered', {
    subscriberCount: deviceListeners.size,
    initialState: currentDevice?.connectionStatus ?? 'disconnected',
  })
  listener(currentDevice)

  return () => {
    deviceListeners.delete(listener)
    logBluetoothDiagnostic('Device update subscriber removed', {
      subscriberCount: deviceListeners.size,
    })
  }
}

export async function disconnectDevice(): Promise<void> {
  logBluetoothDiagnostic('Manual disconnect requested', {
    hasConnectionAttempt: connectPromise !== null,
    hasActiveSession: connectedSession !== null,
    deviceName: connectedSession?.device.name,
  })
  connectAbortController?.abort()

  const session = connectedSession
  if (!session) {
    logBluetoothDiagnostic('No active GATT session to disconnect')
    return
  }

  clearConnection(session, 'intentional')
  const cleanup = (async () => {
    await waitForSensitivityWrites()
    await waitForGestureConfigurationWrites()
    await disconnectTrackpad(session.device)
  })()
  sessionCleanupPromise = cleanup

  try {
    await cleanup
  } finally {
    if (sessionCleanupPromise === cleanup) {
      sessionCleanupPromise = null
    }
  }
}

export function isDeviceConnected(): boolean {
  return (
    connectedSession !== null &&
    isTrackpadConnected(connectedSession.device)
  )
}

export function updateDeviceSensitivity(
  sensitivity: number
): Promise<void> {
  validateSensitivity(sensitivity)

  const session = connectedSession
  if (!session || !isTrackpadConnected(session.device)) {
    return Promise.reject(
      new Error('Connect to the trackpad before changing sensitivity.')
    )
  }

  const normalizedSensitivity = Number(sensitivity.toFixed(3))

  if (
    inFlightSensitivityWrite?.session === session &&
    sameSensitivity(
      inFlightSensitivityWrite.sensitivity,
      normalizedSensitivity
    )
  ) {
    if (pendingSensitivityWrite) {
      pendingSensitivityWrite.resolve()
      pendingSensitivityWrite = null
    }

    return inFlightSensitivityWrite.promise
  }

  if (
    pendingSensitivityWrite?.session === session &&
    sameSensitivity(
      pendingSensitivityWrite.sensitivity,
      normalizedSensitivity
    )
  ) {
    return pendingSensitivityWrite.promise
  }

  if (
    !inFlightSensitivityWrite &&
    currentDevice &&
    sameSensitivity(currentDevice.sensitivity, normalizedSensitivity)
  ) {
    if (pendingSensitivityWrite) {
      pendingSensitivityWrite.resolve()
      pendingSensitivityWrite = null
    }

    return Promise.resolve()
  }

  return enqueueSensitivityWrite(session, normalizedSensitivity).promise
}

export function updateDeviceGestureConfiguration(
  encodedConfiguration: Uint8Array
): Promise<GestureConfigWriteResult> {
  const session = connectedSession
  if (!session || !isTrackpadConnected(session.device)) {
    return Promise.reject(
      new Error('Connect to the trackpad before syncing gesture settings.')
    )
  }
  if (!session.gestureConfigurationCharacteristic) {
    return Promise.resolve({ status: 'unsupported' })
  }

  const characteristic = session.gestureConfigurationCharacteristic
  const configurationCopy = encodedConfiguration.slice()
  const write = gestureConfigurationWritePromise.then(async () => {
    if (
      connectedSession !== session ||
      !isTrackpadConnected(session.device)
    ) {
      throw new Error(
        'The trackpad disconnected before gesture settings were synced.'
      )
    }
    await waitForSensitivityWrites()
    await readSessionConfiguration(session)
    const generation = await writeGestureConfiguration(
      characteristic,
      configurationCopy
    )
    const actual = await readSessionConfiguration(session)
    decodeGestureConfiguration(actual)
    if (actual.byteLength !== configurationCopy.length || configurationCopy.some((byte, i) => byte !== actual.getUint8(i))) {
      throw new Error('Trackpad readback does not match the requested configuration.')
    }
    if (
      connectedSession === session &&
      currentDevice?.gestureCapabilities
    ) {
      publishDevice({
        ...currentDevice,
        gestureCapabilities: {
          ...currentDevice.gestureCapabilities,
          configurationGeneration: generation,
        },
      })
    }
    return { status: 'written' as const, generation }
  })
  gestureConfigurationWritePromise = write.then(
    () => undefined,
    () => undefined
  )
  return write
}

async function readSessionConfiguration(session: TrackpadGattSession): Promise<DataView> {
  const service = await session.device.gatt!.getPrimaryService('12345678-1234-1234-1234-1234567890ab')
  const characteristic = await service.getCharacteristic('12345678-1234-1234-1234-1234567890b0')
  const value = await characteristic.readValue()
  if (connectedSession !== session || !isTrackpadConnected(session.device)) throw new Error('Trackpad disconnected during readback.')
  return value
}

export async function readDeviceGestureConfiguration(): Promise<GestureProfile> {
  const session = connectedSession
  if (!session || !isTrackpadConnected(session.device)) throw new Error('Connect the trackpad first.')
  return decodeGestureConfiguration(await readSessionConfiguration(session))
}
