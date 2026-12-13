import { isValidDevice } from './device.js'

const NODE_DEVICE_ID = /(?:^|-)zb-[0-9a-f]{4}$/i

export const METRIC_OPTIONS = [
  { label: '温度', value: 'temperature' },
  { label: '湿度', value: 'humidity' },
  { label: '光照', value: 'lux' },
  { label: '气压', value: 'pressure' },
  { label: 'CO2', value: 'eco2' },
  { label: 'TVOC', value: 'tvoc' },
  { label: '占用', value: 'occupancy' },
  { label: '雷达', value: 'radar_presence' },
  { label: '开关', value: 'on_off' }
]

export function filterRuleDevices(devices) {
  if (!Array.isArray(devices)) return []
  return devices.filter((device) => {
    if (!device || typeof device.id !== 'string') return false
    return (
      device.type !== 'gateway' &&
      NODE_DEVICE_ID.test(device.id) &&
      isValidDevice(device)
    )
  })
}

export function filterActuatorDevices(devices) {
  return filterRuleDevices(devices).filter(
    (device) => device.capabilities?.switch === true
  )
}

export const FAN_MODE_OPTIONS = [
  { label: '停止', value: 0 },
  { label: '正转', value: 1 },
  { label: '反转', value: 2 }
]

export const BUZZER_VALUE_OPTIONS = [
  { label: '静音', value: 0 },
  { label: '响', value: 1 }
]

export function buildRuleAction(action) {
  if (!action?.device || !action?.command) return null

  const payload = {}
  if (action.command === 'fan') {
    const mode = Number(action.fanMode)
    if (![0, 1, 2].includes(mode)) return null
    payload.mode = mode
  } else if (action.command === 'buzzer') {
    const value = Number(action.buzzerValue)
    if (![0, 1].includes(value)) return null
    payload.value = value
  }

  return {
    type: 'command',
    device: action.device,
    command: action.command,
    payload
  }
}
