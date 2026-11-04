/**
 * 设备显示与分组工具。
 *
 * 背景：
 * - 云 FastAPI 会在 MQTT 上报时自动注册设备，ID 格式 {网关ID}-{节点ID}
 * - 历史遗留的测试设备（无任何遥测）会污染列表，需要过滤
 * - 传感器实际挂在网关上（网关本身无传感器），应按网关分组查看
 */

// 检测 utf8->latin1 乱码特征字符
const MOJIBAKE_PATTERN = /[ÃÂÅÆÇÈÉÊËÌÍÎÏÐÑÒÓÔÕÖ×ØÙÚÛÜÝÞßàáâãäåæçèéêëìíîïðñòóôõö÷øùúûüýþÿ]/i

export function isMojiBake(name) {
  if (!name) return true
  return MOJIBAKE_PATTERN.test(name)
}

export function displayName(device) {
  if (!device) return ''
  const name = device.name
  if (!name || isMojiBake(name)) {
    return device.id || name || ''
  }
  return name
}

/**
 * 判断是否为“有效设备”（非历史测试残留）。
 * 判定规则：
 * - type 为 gateway 的一律有效（网关）
 * - 有真实遥测数据的设备（id 含 zb- 等真实节点前缀）有效
 * - 已知测试残留设备 ID 直接过滤
 */
const LEGACY_TEST_DEVICE_PATTERNS = [
  /^gw-001-sensor-01$/,
  /^gw-001-combined-01$/,
  // 节点 B 历史短地址；当前有效地址为 gw-001-zb-c49d
  /^gw-001-zb-1557$/,
  /^gw-001-zb-162a$/,
  // 节点 A 历史短地址；当前有效地址为 gw-001-zb-82cb
  /^gw-001-zb-2b6a$/
]

export function isValidDevice(device) {
  if (!device) return false
  if (device.type === 'gateway') return true
  if (LEGACY_TEST_DEVICE_PATTERNS.some((re) => re.test(device.id))) return false
  // 其他 sensor 设备保留（可能是真实节点）
  return true
}

/**
 * 将设备列表按网关分组。
 * 返回: [{ gateway, children: [...] }]
 * - gateway：type === 'gateway' 的设备
 * - children：parentId/parent_id 指向该网关，或 id 以 `${gateway.id}-` 开头的 sensor
 */
export function groupByGateway(devices) {
  const valid = devices.filter(isValidDevice)
  const gateways = valid.filter((d) => d.type === 'gateway')
  const sensors = valid.filter((d) => d.type !== 'gateway')

  // 如果没有显式 gateway，把 id 最短的作为根网关
  const effectiveGateways = gateways.length > 0
    ? gateways
    : [valid.find((d) => d.id === 'gw-001') || valid[0]].filter(Boolean)

  return effectiveGateways.map((gw) => {
    const children = sensors.filter((s) => {
      if (s.parentId || s.parent_id) return (s.parentId || s.parent_id) === gw.id
      return s.id.startsWith(`${gw.id}-`) && s.id !== gw.id
    })
    return { gateway: gw, children }
  })
}
