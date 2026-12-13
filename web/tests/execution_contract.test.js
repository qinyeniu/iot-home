import test from 'node:test'
import assert from 'node:assert/strict'

import {
  EXECUTION_STATUS_OPTIONS,
  executionStatusMeta,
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
