
import type { TrackpadDevice } from '../types/device'
import {
  connectToTrackpad,
  disconnectTrackpad,
  isTrackpadConnected,
  onTrackpadDisconnect,
  parseBatteryLevel,
  validateSensitivity,
  writeSensitivity,
} from './bluetooth'

import type { TrackpadGattSession } from './bluetooth'

export type TrackpadDisconnectReason = 'intentional' | 'unexpected'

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
let removeDisconnectListener: (() => void) | null = null
let removeBatteryListener: (() => void) | null = null
let connectPromise: Promise<TrackpadDevice> | null = null
let connectAbortController: AbortController | null = null
let pendingSensitivityWrite: SensitivityWriteRequest | null = null
let inFlightSensitivityWrite: SensitivityWriteRequest | null = null
let sensitivityWriteRunner: Promise<void> | null = null

const deviceListeners = new Set<DeviceUpdateListener>()

function sameSensitivity(first: number, second: number): boolean {
  return Math.abs(first - second) < 0.0005
}

function publishDevice(
  device: TrackpadDevice | null,
  disconnectReason?: TrackpadDisconnectReason
): void {
  currentDevice = device
  deviceListeners.forEach((listener) =>
    listener(device, disconnectReason)
  )
}

function clearConnection(
  session: TrackpadGattSession,
  disconnectReason: TrackpadDisconnectReason
): void {
  if (connectedSession !== session) return

  if (pendingSensitivityWrite) {
    pendingSensitivityWrite.reject(
      new Error('The trackpad disconnected before the write completed.')
    )
    pendingSensitivityWrite = null
  }

  removeDisconnectListener?.()
  removeDisconnectListener = null
  removeBatteryListener?.()
  removeBatteryListener = null
  connectedSession = null
  publishDevice(null, disconnectReason)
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
  }
}

async function connectAndRead(
  signal: AbortSignal
): Promise<TrackpadDevice> {
  const session = await connectToTrackpad(signal)
  if (signal.aborted) {
    disconnectTrackpad(session.device)
    throw new DOMException(
      'The Bluetooth connection attempt was cancelled.',
      'AbortError'
    )
  }

  if (!isTrackpadConnected(session.device)) {
    throw new Error('The Bluetooth connection closed during setup.')
  }

  connectedSession = session
  publishDevice(createTrackpadDevice(session))
  removeDisconnectListener = onTrackpadDisconnect(
    session.device,
    () => clearConnection(session, 'unexpected')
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
      await batteryCharacteristic.startNotifications()
    } catch (error) {
      if (signal.aborted) {
        throw new DOMException(
          'The Bluetooth connection attempt was cancelled.',
          'AbortError'
        )
      }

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

  if (
    signal.aborted ||
    connectedSession !== session ||
    !currentDevice ||
    !isTrackpadConnected(session.device)
  ) {
    clearConnection(session, signal.aborted ? 'intentional' : 'unexpected')
    disconnectTrackpad(session.device)
    if (signal.aborted) {
      throw new DOMException(
        'The Bluetooth connection attempt was cancelled.',
        'AbortError'
      )
    }

    throw new Error('The Bluetooth connection closed during setup.')
  }

  return currentDevice
}

export async function connectDevice(): Promise<TrackpadDevice> {
  if (connectPromise) {
    return connectPromise
  }

  if (
    connectedSession &&
    isTrackpadConnected(connectedSession.device) &&
    currentDevice
  ) {
    return currentDevice
  }

  if (connectedSession) {
    clearConnection(connectedSession, 'unexpected')
  }

  const abortController = new AbortController()
  connectAbortController = abortController
  const pendingConnection = connectAndRead(abortController.signal)
  connectPromise = pendingConnection

  try {
    return await pendingConnection
  } finally {
    if (connectPromise === pendingConnection) {
      connectPromise = null
      connectAbortController = null
    }
  }
}

export function subscribeToDeviceUpdates(
  listener: DeviceUpdateListener
): () => void {
  deviceListeners.add(listener)
  listener(currentDevice)

  return () => {
    deviceListeners.delete(listener)
  }
}

export function disconnectDevice(): void {
  connectAbortController?.abort()

  const session = connectedSession
  if (!session) return

  clearConnection(session, 'intentional')
  disconnectTrackpad(session.device)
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
