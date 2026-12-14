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

const HEX_COLOR = /^#[0-9a-f]{6}$/i

export function parseHexColor(value) {
  if (typeof value !== 'string' || !HEX_COLOR.test(value)) return null
  return Number.parseInt(value.slice(1), 16)
}

function rgbToHex(value) {
  if (!Number.isInteger(value) || value < 0 || value > 0xffffff) {
    return null
  }
  return `#${value.toString(16).padStart(6, '0')}`
}

export function ruleActionColor(action) {
  const payload = action?.payload
  if (!payload || typeof payload !== 'object') return '#ff0000'
  if (payload.rgb !== undefined) {
    return rgbToHex(payload.rgb) || '#ff0000'
  }
  const channels = [payload.r, payload.g, payload.b]
  if (
    channels.every(
      (channel) =>
        Number.isInteger(channel) && channel >= 0 && channel <= 255
    )
  ) {
    return `#${channels
      .map((channel) => channel.toString(16).padStart(2, '0'))
      .join('')}`
  }
  return '#ff0000'
}

export function buildRuleAction(action) {
  if (!action?.command) return null

  if (action.command === 'delay') {
    const seconds = action.delaySec
    if (
      !Number.isInteger(seconds) ||
      seconds < 1 ||
      seconds > 86400
    ) {
      return null
    }
    return { type: 'delay', delay_ms: seconds * 1000 }
  }

  if (!action?.device) return null

  const payload = {}
  if (action.command === 'fan') {
    const mode = Number(action.fanMode)
    if (![0, 1, 2].includes(mode)) return null
    payload.mode = mode
  } else if (action.command === 'buzzer') {
    const value = Number(action.buzzerValue)
    if (![0, 1].includes(value)) return null
    payload.value = value
  } else if (action.command === 'ws2812') {
    const rgb = parseHexColor(action.wsColor)
    if (rgb === null) return null
    payload.rgb = rgb
  }

  return {
    type: 'command',
    device: action.device,
    command: action.command,
    payload
  }
}

export const EXECUTION_STATUS_OPTIONS = [
  { label: '已确认', value: 'confirmed', type: 'success' },
  { label: '部分完成', value: 'partial', type: 'warning' },
  { label: '已派发', value: 'dispatched', type: 'info' },
  { label: '失败', value: 'failed', type: 'danger' }
]

export function executionStatusMeta(status) {
  const matched = EXECUTION_STATUS_OPTIONS.find((item) => item.value === status)
  if (matched) {
    return { label: matched.label, type: matched.type }
  }
  return { label: status || '-', type: 'info' }
}

export function summarizeExecutionResults(results) {
  if (!Array.isArray(results) || !results.length) return '-'
  const accepted = results.filter((item) => item?.accepted === true).length
  const rejected = results.length - accepted
  return rejected ? `${accepted} 已接受 / ${rejected} 被拒绝` : `${accepted} 已接受`
}

export function formatExecutionTime(value) {
  if (typeof value !== 'string' || !value) return '-'
  return value.replace('T', ' ').slice(0, 19)
}

export function executionActionRows(execution) {
  const actions = Array.isArray(execution?.actions) ? execution.actions : []
  const results = Array.isArray(execution?.results) ? execution.results : []
  if (!actions.length && !results.length) return []

  const count = Math.min(Math.max(actions.length, results.length), 50)
  const rows = []
  for (let i = 0; i < count; i += 1) {
    const action =
      actions[i] && typeof actions[i] === 'object' ? actions[i] : {}
    const result =
      results[i] && typeof results[i] === 'object' ? results[i] : {}
    rows.push({
      index: i + 1,
      type: action.type || result.type || 'command',
      device: action.device || result.device || '',
      command: action.command || result.command || '',
      payload:
        action.payload && typeof action.payload === 'object'
          ? action.payload
          : null,
      accepted: typeof result.accepted === 'boolean' ? result.accepted : null,
      error: typeof result.error === 'string' ? result.error : ''
    })
  }
  return rows
}

export function formatExecutionPayload(payload) {
  if (!payload || typeof payload !== 'object') return '-'
  try {
    return JSON.stringify(payload)
  } catch (e) {
    return '-'
  }
}

export function executionPageInfo(offset, limit, returned) {
  const safeLimit = Number.isInteger(limit) && limit > 0 ? limit : 50
  const safeOffset = Number.isInteger(offset) && offset > 0 ? offset : 0
  const count = Number.isInteger(returned) && returned > 0 ? returned : 0
  return {
    page: Math.floor(safeOffset / safeLimit) + 1,
    hasPrev: safeOffset > 0,
    hasNext: count >= safeLimit
  }
}

export const FIRMWARE_RULE_MAX_BYTES = 512

function shortRuleNodeId(value, gatewayId) {
  if (typeof value !== 'string') return value
  const normalized = value.trim().toLowerCase()
  const prefix = `${String(gatewayId || '').trim().toLowerCase()}-`
  if (prefix.length > 1 && normalized.startsWith(prefix)) {
    return normalized.slice(prefix.length)
  }
  return normalized
}

export function firmwareRuleSize(rule) {
  if (!rule || typeof rule !== 'object') return 0
  const gatewayId =
    typeof rule.gatewayId === 'string' && rule.gatewayId
      ? rule.gatewayId
      : 'gw-001'
  const conditions =
    rule.conditions && typeof rule.conditions === 'object'
      ? rule.conditions
      : {}
  const key = conditions.any !== undefined ? 'any' : 'all'
  const conditionList = Array.isArray(conditions[key]) ? conditions[key] : []
  const actions = Array.isArray(rule.actions) ? rule.actions : []
  if (!conditionList.length || !actions.length) return 0

  const firmwareRule = {
    rule_id: `${gatewayId}-rule-0000`,
    version: 1,
    enabled: !!rule.enabled,
    priority: rule.priority ?? 0,
    scope: rule.scope || 'gateway',
    target: rule.target || gatewayId,
    conditions: {
      [key]: conditionList.map((condition) => ({
        ...condition,
        device: shortRuleNodeId(condition.device, gatewayId)
      }))
    },
    actions: actions.map((action) => ({
      ...(action.type === 'delay'
        ? { type: 'delay', delay_ms: action.delay_ms }
        : {
            type: action.type || 'command',
            device: shortRuleNodeId(action.device, gatewayId),
            command: action.command,
            payload: action.payload ?? {}
          })
    }))
  }
  return new TextEncoder().encode(JSON.stringify(firmwareRule)).length
}
