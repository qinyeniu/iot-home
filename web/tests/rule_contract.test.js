import test from 'node:test'
import assert from 'node:assert/strict'

import {
  METRIC_OPTIONS,
  buildRuleAction,
  filterActuatorDevices,
  filterRuleDevices,
  ruleActionColor
} from '../src/utils/rules.js'

test('规则指标使用后端规范字段名', () => {
  const values = METRIC_OPTIONS.map((item) => item.value)

  assert.ok(values.includes('lux'))
  assert.ok(values.includes('radar_presence'))
  assert.ok(!values.includes('illuminance'))
  assert.ok(!values.includes('radar'))
})

test('规则设备使用 id 并排除网关和测试残留设备', () => {
  const devices = [
    { id: 'gw-001', type: 'gateway' },
    { id: 'gw-001-zb-9f70', type: 'sensor' },
    { id: 'gw-001-sensor-01', type: 'sensor' },
    { id: 'gw-001-zb-1557', type: 'sensor' }
  ]

  assert.deepEqual(
    filterRuleDevices(devices).map((device) => device.id),
    ['gw-001-zb-9f70']
  )
})

test('动作设备只保留具备 switch 能力的节点', () => {
  const devices = [
    {
      id: 'gw-001-zb-9f70',
      type: 'sensor',
      capabilities: { sensors: [], switch: true }
    },
    {
      id: 'gw-001-zb-c49d',
      type: 'sensor',
      capabilities: { sensors: ['lux'], switch: false }
    },
    {
      id: 'gw-001-zb-1111',
      type: 'sensor'
    }
  ]

  assert.deepEqual(
    filterActuatorDevices(devices).map((device) => device.id),
    ['gw-001-zb-9f70']
  )
})

test('规则动作按命令构造后端 payload', () => {
  assert.deepEqual(
    buildRuleAction({
      device: 'gw-001-zb-9f70',
      command: 'on',
      fanMode: 1
    }),
    {
      type: 'command',
      device: 'gw-001-zb-9f70',
      command: 'on',
      payload: {}
    }
  )

  assert.deepEqual(
    buildRuleAction({
      device: 'gw-001-zb-9f70',
      command: 'fan',
      fanMode: 2
    }),
    {
      type: 'command',
      device: 'gw-001-zb-9f70',
      command: 'fan',
      payload: { mode: 2 }
    }
  )

  assert.equal(
    buildRuleAction({
      device: 'gw-001-zb-9f70',
      command: 'fan',
      fanMode: 9
    }),
    null
  )

  assert.deepEqual(
    buildRuleAction({
      device: 'gw-001-zb-9f70',
      command: 'buzzer',
      buzzerValue: 1
    }),
    {
      type: 'command',
      device: 'gw-001-zb-9f70',
      command: 'buzzer',
      payload: { value: 1 }
    }
  )

  assert.equal(
    buildRuleAction({
      device: 'gw-001-zb-9f70',
      command: 'buzzer',
      buzzerValue: 2
    }),
    null
  )

  assert.deepEqual(
    buildRuleAction({
      device: 'gw-001-zb-9f70',
      command: 'ws2812',
      wsColor: '#00ff00'
    }),
    {
      type: 'command',
      device: 'gw-001-zb-9f70',
      command: 'ws2812',
      payload: { rgb: 0x00ff00 }
    }
  )

  assert.equal(
    buildRuleAction({
      device: 'gw-001-zb-9f70',
      command: 'ws2812',
      wsColor: '#12345'
    }),
    null
  )
})

test('延时动作按秒构造 delay_ms 并拒绝越界值', () => {
  assert.deepEqual(
    buildRuleAction({
      command: 'delay',
      delaySec: 60
    }),
    {
      type: 'delay',
      delay_ms: 60000
    }
  )

  for (const delaySec of [0, -1, 86401, 1.5, '60', null]) {
    assert.equal(
      buildRuleAction({
        command: 'delay',
        delaySec
      }),
      null,
      `delaySec=${delaySec}`
    )
  }
})

test('编辑 WS2812 动作时兼容 rgb 与 r/g/b payload', () => {
  assert.equal(
    ruleActionColor({ payload: { rgb: 0x00ff00 } }),
    '#00ff00'
  )
  assert.equal(
    ruleActionColor({ payload: { r: 1, g: 2, b: 3 } }),
    '#010203'
  )
  assert.equal(
    ruleActionColor({ payload: { rgb: -1 } }),
    '#ff0000'
  )
})
