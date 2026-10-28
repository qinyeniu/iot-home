/**
 * 设备显示工具：云端设备名可能因 MySQL 编码问题出现乱码（如 å®¢åŽ…ç½‘å…³），
 * 或为空。此时回退显示设备 ID，保证界面可读。
 */

// 检测是否包含典型的 utf8->latin1 乱码字节序列（å/æ/è/ç 等常见乱码字符）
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
