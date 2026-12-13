import test from 'node:test'
import assert from 'node:assert/strict'

import {
  EXECUTION_STATUS_OPTIONS,
  executionActionRows,
  executionPageInfo,
  executionStatusMeta,
  formatExecutionPayload,
  formatExecutionTime,
  summarizeExecutionResults
} from '../src/utils/rules.js'

test('执行状态选项与后端四个终态一致', () => {
  assert.deepEqual(
    EXECUTION_STATUS_OPTIONS.map((item) => item.value),
    ['confirmed', 'partial', 'dispatched', 'failed']
  )
})

test('执行状态映射未知值时原样显示且不崩溃', () => {
  assert.equal(executionStatusMeta('failed').label, '失败')
  assert.equal(executionStatusMeta('partial').label, '部分完成')
  assert.deepEqual(executionStatusMeta('unknown'), {
    label: 'unknown',
    type: 'info'
  })
  assert.deepEqual(executionStatusMeta(''), { label: '-', type: 'info' })
})

test('执行结果摘要区分接受与被拒绝', () => {
  assert.equal(
    summarizeExecutionResults([
      { accepted: true },
      { accepted: false, error: 'unsupported' }
    ]),
    '1 已接受 / 1 被拒绝'
  )
  assert.equal(
    summarizeExecutionResults([{ accepted: true }, { accepted: true }]),
    '2 已接受'
  )
  assert.equal(summarizeExecutionResults([]), '-')
  assert.equal(summarizeExecutionResults(null), '-')
})

test('执行时间只保留到秒，非法值显示横线', () => {
  assert.equal(
    formatExecutionTime('2026-12-13T10:20:30.123456'),
    '2026-12-13 10:20:30'
  )
  assert.equal(formatExecutionTime(null), '-')
  assert.equal(formatExecutionTime(123), '-')
})

test('执行详情按索引合并动作与结果', () => {
  const rows = executionActionRows({
    actions: [
      { type: 'command', device: 'gw-001-zb-2b6a', command: 'on', payload: {} },
      { type: 'command', device: 'gw-001-zb-2b6a', command: 'fan', payload: { mode: 1 } }
    ],
    results: [
      { accepted: true, device: 'gw-001-zb-2b6a', command: 'on' },
      { accepted: false, error: 'unsupported' }
    ]
  })

  assert.equal(rows.length, 2)
  assert.deepEqual(rows[0], {
    index: 1,
    type: 'command',
    device: 'gw-001-zb-2b6a',
    command: 'on',
    payload: {},
    accepted: true,
    error: ''
  })
  assert.equal(rows[1].accepted, false)
  assert.equal(rows[1].error, 'unsupported')
})

test('缺少结果时保持未确认，缺少动作时回退到结果行', () => {
  const pending = executionActionRows({
    actions: [{ type: 'command', device: 'gw-001-zb-2b6a', command: 'off' }],
    results: []
  })
  assert.equal(pending.length, 1)
  assert.equal(pending[0].accepted, null)

  const fallback = executionActionRows({
    results: [
      { type: 'alert', accepted: true, device: '', command: '' },
      { type: 'command', accepted: false, device: 'x', command: 'fan' }
    ]
  })
  assert.equal(fallback.length, 2)
  assert.equal(fallback[0].type, 'alert')
  assert.equal(fallback[1].command, 'fan')
})

test('执行详情对空值和异常输入返回空数组', () => {
  assert.deepEqual(executionActionRows(null), [])
  assert.deepEqual(executionActionRows({ actions: 'bad', results: {} }), [])
})

test('动作参数格式化为紧凑 JSON', () => {
  assert.equal(formatExecutionPayload({ mode: 1 }), '{"mode":1}')
  assert.equal(formatExecutionPayload({}), '{}')
  assert.equal(formatExecutionPayload(null), '-')
  assert.equal(formatExecutionPayload('bad'), '-')
})

test('执行记录分页根据本页条数判断上一页/下一页', () => {
  assert.deepEqual(executionPageInfo(0, 50, 50), {
    page: 1,
    hasPrev: false,
    hasNext: true
  })
  assert.deepEqual(executionPageInfo(50, 50, 20), {
    page: 2,
    hasPrev: true,
    hasNext: false
  })
  assert.deepEqual(executionPageInfo(50, 50, 0), {
    page: 2,
    hasPrev: true,
    hasNext: false
  })
  assert.deepEqual(executionPageInfo(-1, 50, 3), {
    page: 1,
    hasPrev: false,
    hasNext: false
  })
})
