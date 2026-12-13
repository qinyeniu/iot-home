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
