<template>
  <el-card shadow="never">
    <template #header>
      <div class="card-header">
        <span class="section-title">规则引擎</span>
        <div class="header-actions">
          <el-select
            v-model="gatewayFilter"
            placeholder="全部网关"
            clearable
            style="width: 180px; margin-right: 8px"
            @change="loadAll"
          >
            <el-option label="gw-001" value="gw-001" />
          </el-select>
          <el-button type="primary" @click="openDialog()">新增规则</el-button>
        </div>
      </div>
    </template>

    <el-table :data="rules" v-loading="loading" stripe>
      <el-table-column prop="name" label="规则名称" min-width="130" />
      <el-table-column prop="ruleId" label="规则ID" min-width="150" show-overflow-tooltip />
      <el-table-column prop="priority" label="优先级" width="80" />
      <el-table-column label="版本" width="70" align="center">
        <template #default="{ row }">v{{ row.version }}</template>
      </el-table-column>
      <el-table-column prop="scope" label="范围" width="80" align="center" />
      <el-table-column label="启用" width="90">
        <template #default="{ row }">
          <el-switch
            :model-value="!!row.enabled"
            :loading="row._toggling"
            @change="(val) => toggle(row, val)"
          />
        </template>
      </el-table-column>
      <el-table-column label="下发状态" width="110">
        <template #default="{ row }">
          <el-tooltip
            v-if="row.mqttOp"
            :content="`${row.mqttOp}${row.mqttPublished ? ' 已发布' : ' 未发布'}`"
            placement="top"
          >
            <el-tag :type="row.mqttPublished ? 'success' : 'warning'" size="small">
              {{ row.mqttOp }}
            </el-tag>
          </el-tooltip>
          <span v-else>-</span>
        </template>
      </el-table-column>
      <el-table-column label="操作" width="150">
        <template #default="{ row }">
          <el-button link type="primary" @click="openDialog(row)">编辑</el-button>
          <el-button link type="danger" @click="remove(row)">删除</el-button>
        </template>
      </el-table-column>
    </el-table>

    <el-dialog v-model="dialogVisible" :title="editing ? '编辑规则' : '新增规则'" width="680px" top="6vh">
      <el-form :model="form" label-width="90px">
        <el-row :gutter="12">
          <el-col :span="12">
            <el-form-item label="规则名称" required>
              <el-input v-model="form.name" placeholder="例如：温度过高开风扇" />
            </el-form-item>
          </el-col>
          <el-col :span="12">
            <el-form-item label="目标网关" required>
              <el-select v-model="form.gatewayId" style="width: 100%">
                <el-option label="gw-001" value="gw-001" />
              </el-select>
            </el-form-item>
          </el-col>
        </el-row>
        <el-row :gutter="12">
          <el-col :span="8">
            <el-form-item label="优先级">
              <el-input-number v-model="form.priority" :min="0" :max="100" style="width: 100%" />
            </el-form-item>
          </el-col>
          <el-col :span="8">
            <el-form-item label="范围">
              <el-select v-model="form.scope" style="width: 100%">
                <el-option label="网关级" value="gateway" />
                <el-option label="节点级" value="node" />
              </el-select>
            </el-form-item>
          </el-col>
          <el-col :span="8">
            <el-form-item label="目标">
              <el-input v-model="form.target" placeholder="留空则默认网关" />
            </el-form-item>
          </el-col>
        </el-row>

        <el-divider content-position="left">触发条件（conditions）</el-divider>
        <el-form-item label="条件组合">
          <el-radio-group v-model="form.conditionLogic" size="small">
            <el-radio-button label="all">全部满足 (all)</el-radio-button>
            <el-radio-button label="any">任一满足 (any)</el-radio-button>
          </el-radio-group>
        </el-form-item>
        <div v-for="(cond, ci) in form.conditions" :key="ci" class="cond-row">
          <el-select v-model="cond.device" placeholder="设备" style="width: 130px">
            <el-option v-for="d in ruleDevices" :key="d.id" :label="d.id" :value="d.id" />
          </el-select>
          <el-select v-model="cond.metric" placeholder="指标" style="width: 110px">
            <el-option v-for="m in metricOptions" :key="m.value" :label="m.label" :value="m.value" />
          </el-select>
          <el-select v-model="cond.operator" style="width: 90px">
            <el-option v-for="op in operatorOptions" :key="op" :label="op" :value="op" />
          </el-select>
          <el-input v-model.number="cond.value" placeholder="阈值" style="width: 100px" />
          <el-button link type="danger" :disabled="form.conditions.length <= 1" @click="form.conditions.splice(ci, 1)">
            删除
          </el-button>
        </div>
        <el-button size="small" @click="addCondition">+ 添加条件</el-button>

        <el-divider content-position="left">执行动作（actions）</el-divider>
        <div v-for="(act, ai) in form.actions" :key="ai" class="cond-row">
          <el-select
            v-if="act.command !== 'delay'"
            v-model="act.device"
            placeholder="目标设备"
            style="width: 160px"
          >
            <el-option v-for="d in actuatorDevices" :key="d.id" :label="d.id" :value="d.id" />
          </el-select>
          <el-select v-model="act.command" style="width: 130px">
            <el-option label="开" value="on" />
            <el-option label="关" value="off" />
            <el-option label="切换" value="toggle" />
            <el-option label="风扇" value="fan" />
            <el-option label="蜂鸣器" value="buzzer" />
            <el-option label="WS2812" value="ws2812" />
            <el-option label="延时" value="delay" />
          </el-select>
          <template v-if="act.command === 'delay'">
            <el-input-number
              v-model="act.delaySec"
              :min="1"
              :max="86400"
              :step="1"
              style="width: 140px"
            />
            <span class="delay-unit">秒</span>
          </template>
          <el-select
            v-if="act.command === 'fan'"
            v-model.number="act.fanMode"
            style="width: 100px"
          >
            <el-option
              v-for="mode in fanModeOptions"
              :key="mode.value"
              :label="mode.label"
              :value="mode.value"
            />
          </el-select>
          <el-select
            v-if="act.command === 'buzzer'"
            v-model.number="act.buzzerValue"
            style="width: 100px"
          >
            <el-option
              v-for="option in buzzerValueOptions"
              :key="option.value"
              :label="option.label"
              :value="option.value"
            />
          </el-select>
          <el-color-picker
            v-if="act.command === 'ws2812'"
            v-model="act.wsColor"
          />
          <el-button link type="danger" :disabled="form.actions.length <= 1" @click="form.actions.splice(ai, 1)">
            删除
          </el-button>
        </div>
        <el-button size="small" @click="addAction">+ 添加动作</el-button>
        <div
          class="rule-size-hint"
          :class="{ 'over-limit': formFirmwareBytes > FIRMWARE_RULE_MAX_BYTES }"
        >
          固件规则体积约 {{ formFirmwareBytes }} / {{ FIRMWARE_RULE_MAX_BYTES }} B
        </div>

        <el-form-item label="是否启用" style="margin-top: 16px">
          <el-switch v-model="form.enabled" />
        </el-form-item>
      </el-form>
      <template #footer>
        <el-button @click="dialogVisible = false">取消</el-button>
        <el-button type="primary" :loading="saving" @click="save">保存</el-button>
      </template>
    </el-dialog>
  </el-card>

  <el-card shadow="never" class="executions-card">
    <template #header>
      <div class="card-header">
        <span class="section-title">执行记录</span>
        <div class="header-actions">
          <el-select
            v-model="executionStatusFilter"
            placeholder="全部状态"
            clearable
            style="width: 140px; margin-right: 8px"
            @change="resetExecutions"
          >
            <el-option
              v-for="option in executionStatusOptions"
              :key="option.value"
              :label="option.label"
              :value="option.value"
            />
          </el-select>
          <el-button @click="loadExecutions">刷新</el-button>
        </div>
      </div>
    </template>

    <el-table :data="executions" v-loading="executionsLoading" stripe size="small">
      <el-table-column label="时间" width="170">
        <template #default="{ row }">{{ formatExecutionTime(row.receivedAt) }}</template>
      </el-table-column>
      <el-table-column prop="ruleId" label="规则ID" min-width="150" show-overflow-tooltip />
      <el-table-column label="触发设备" min-width="150" show-overflow-tooltip>
        <template #default="{ row }">{{ row.triggerDevice || '-' }}</template>
      </el-table-column>
      <el-table-column label="动作结果" min-width="160">
        <template #default="{ row }">{{ summarizeExecutionResults(row.results) }}</template>
      </el-table-column>
      <el-table-column label="状态" width="100" align="center">
        <template #default="{ row }">
          <el-tag :type="executionStatusMeta(row.status).type" size="small">
            {{ executionStatusMeta(row.status).label }}
          </el-tag>
        </template>
      </el-table-column>
      <el-table-column label="原因" min-width="170" show-overflow-tooltip>
        <template #default="{ row }">{{ row.error || '-' }}</template>
      </el-table-column>
      <el-table-column label="操作" width="80" align="center">
        <template #default="{ row }">
          <el-button link type="primary" @click="openExecution(row)">详情</el-button>
        </template>
      </el-table-column>
    </el-table>
    <div v-if="!executions.length && !executionsLoading" class="empty-hint">
      暂无执行记录
    </div>
    <div class="pager">
      <span>第 {{ executionPage.page }} 页 · 本页 {{ executions.length }} 条</span>
      <el-button size="small" :disabled="!executionPage.hasPrev" @click="prevExecutionPage">
        上一页
      </el-button>
      <el-button size="small" :disabled="!executionPage.hasNext" @click="nextExecutionPage">
        下一页
      </el-button>
    </div>

    <el-dialog v-model="executionDialogVisible" title="执行详情" width="760px" top="6vh">
      <template v-if="currentExecution">
        <el-descriptions :column="2" border size="small">
          <el-descriptions-item label="执行ID">
            {{ currentExecution.executionId }}
          </el-descriptions-item>
          <el-descriptions-item label="状态">
            <el-tag :type="executionStatusMeta(currentExecution.status).type" size="small">
              {{ executionStatusMeta(currentExecution.status).label }}
            </el-tag>
          </el-descriptions-item>
          <el-descriptions-item label="规则">
            {{ currentExecution.ruleId }} / v{{ currentExecution.ruleVersion ?? '-' }}
          </el-descriptions-item>
          <el-descriptions-item label="触发设备">
            {{ currentExecution.triggerDevice || '-' }}
          </el-descriptions-item>
          <el-descriptions-item label="事件时间">
            {{ formatExecutionTime(currentExecution.eventTs) }}
          </el-descriptions-item>
          <el-descriptions-item label="接收时间">
            {{ formatExecutionTime(currentExecution.receivedAt) }}
          </el-descriptions-item>
          <el-descriptions-item label="确认时间">
            {{ formatExecutionTime(currentExecution.confirmedAt) }}
          </el-descriptions-item>
          <el-descriptions-item label="原因">
            {{ currentExecution.error || '-' }}
          </el-descriptions-item>
        </el-descriptions>

        <el-divider content-position="left">动作结果</el-divider>
        <el-table :data="currentExecutionActions" size="small" border>
          <el-table-column prop="index" label="#" width="50" align="center" />
          <el-table-column prop="type" label="类型" width="90" />
          <el-table-column prop="device" label="设备" min-width="150" show-overflow-tooltip />
          <el-table-column prop="command" label="命令" width="90" />
          <el-table-column label="参数" min-width="120" show-overflow-tooltip>
            <template #default="{ row }">{{ formatExecutionPayload(row.payload) }}</template>
          </el-table-column>
          <el-table-column label="接受" width="80" align="center">
            <template #default="{ row }">
              <el-tag v-if="row.accepted === true" type="success" size="small">是</el-tag>
              <el-tag v-else-if="row.accepted === false" type="danger" size="small">否</el-tag>
              <el-tag v-else type="info" size="small">未知</el-tag>
            </template>
          </el-table-column>
          <el-table-column prop="error" label="错误" min-width="120" show-overflow-tooltip>
            <template #default="{ row }">{{ row.error || '-' }}</template>
          </el-table-column>
        </el-table>

        <el-divider content-position="left">触发快照</el-divider>
        <pre class="snapshot">{{ formatExecutionPayload(currentExecution.triggerSnapshot) }}</pre>
      </template>
    </el-dialog>
  </el-card>
</template>

<script setup>
import { ref, reactive, computed, onMounted } from 'vue'
import { ElMessage, ElMessageBox } from 'element-plus'
import {
  listRules, createRule, updateRule, deleteRule, enableRule, disableRule,
  listDevices, listRuleExecutions
} from '../api'
import {
  buildRuleAction,
  BUZZER_VALUE_OPTIONS,
  EXECUTION_STATUS_OPTIONS,
  FIRMWARE_RULE_MAX_BYTES,
  executionActionRows,
  executionPageInfo,
  executionStatusMeta,
  FAN_MODE_OPTIONS,
  filterActuatorDevices,
  filterRuleDevices,
  firmwareRuleSize,
  formatExecutionPayload,
  formatExecutionTime,
  METRIC_OPTIONS,
  ruleActionColor,
  summarizeExecutionResults
} from '../utils/rules'

const rules = ref([])
const devices = ref([])
const loading = ref(false)
const executions = ref([])
const executionsLoading = ref(false)
const executionOffset = ref(0)
const executionLimit = 50
const executionDialogVisible = ref(false)
const currentExecution = ref(null)
const dialogVisible = ref(false)
const editing = ref(null)
const saving = ref(false)
const gatewayFilter = ref('')
const executionStatusFilter = ref('')
const ruleDevices = computed(() => filterRuleDevices(devices.value))
const actuatorDevices = computed(() => filterActuatorDevices(devices.value))
const fanModeOptions = FAN_MODE_OPTIONS
const buzzerValueOptions = BUZZER_VALUE_OPTIONS
const executionStatusOptions = EXECUTION_STATUS_OPTIONS
const currentExecutionActions = computed(() =>
  executionActionRows(currentExecution.value)
)
const executionPage = computed(() =>
  executionPageInfo(
    executionOffset.value,
    executionLimit,
    executions.value.length
  )
)
const formFirmwareBytes = computed(() =>
  firmwareRuleSize({
    gatewayId: form.gatewayId,
    priority: form.priority,
    scope: form.scope,
    target: form.target || form.gatewayId,
    enabled: form.enabled,
    conditions: buildConditions(),
    actions: buildActions()
  })
)

const metricOptions = METRIC_OPTIONS
const operatorOptions = ['eq', 'ne', 'gt', 'ge', 'lt', 'le']

const emptyCondition = () => ({ type: 'metric', device: '', metric: 'temperature', operator: 'gt', value: 0 })
const emptyAction = () => ({
  type: 'command',
  device: '',
  command: 'on',
  payload: {},
  fanMode: 1,
  buzzerValue: 1,
  delaySec: 60,
  wsColor: '#ff0000'
})

const form = reactive({
  name: '',
  gatewayId: 'gw-001',
  priority: 0,
  scope: 'gateway',
  target: '',
  conditionLogic: 'all',
  conditions: [emptyCondition()],
  actions: [emptyAction()],
  enabled: true
})

async function load() {
  loading.value = true
  try {
    const params = gatewayFilter.value ? { gatewayId: gatewayFilter.value } : undefined
    rules.value = await listRules(params)
  } catch (e) {
    // 错误已由拦截器提示
    rules.value = []
  } finally {
    loading.value = false
  }
}

async function loadDevices() {
  try {
    devices.value = await listDevices()
  } catch (e) {
    devices.value = []
  }
}

async function loadExecutions() {
  executionsLoading.value = true
  try {
    const params = { offset: executionOffset.value, limit: executionLimit }
    if (gatewayFilter.value) params.gatewayId = gatewayFilter.value
    if (executionStatusFilter.value) params.status = executionStatusFilter.value
    executions.value = await listRuleExecutions(params)
  } catch (e) {
    // 错误已由拦截器提示
    executions.value = []
  } finally {
    executionsLoading.value = false
  }
}

function loadAll() {
  executionOffset.value = 0
  load()
  loadExecutions()
}

function resetExecutions() {
  executionOffset.value = 0
  loadExecutions()
}

function prevExecutionPage() {
  if (executionOffset.value <= 0) return
  executionOffset.value = Math.max(0, executionOffset.value - executionLimit)
  loadExecutions()
}

function nextExecutionPage() {
  if (!executionPage.value.hasNext) return
  executionOffset.value += executionLimit
  loadExecutions()
}

function openExecution(row) {
  currentExecution.value = row
  executionDialogVisible.value = true
}

function resetForm() {
  form.name = ''
  form.gatewayId = 'gw-001'
  form.priority = 0
  form.scope = 'gateway'
  form.target = ''
  form.conditionLogic = 'all'
  form.conditions = [emptyCondition()]
  form.actions = [emptyAction()]
  form.enabled = true
}

function openDialog(row) {
  editing.value = row || null
  if (row) {
    const conds = (row.conditions && row.conditions.all) || []
    form.name = row.name || ''
    form.gatewayId = row.gatewayId || 'gw-001'
    form.priority = row.priority ?? 0
    form.scope = row.scope || 'gateway'
    form.target = row.target || ''
    form.conditionLogic = row.conditions && row.conditions.any ? 'any' : 'all'
    form.conditions = conds.length ? conds.map((c) => ({ ...c })) : [emptyCondition()]
    form.actions = (row.actions || []).map((a) => ({
      ...a,
      command: a.type === 'delay' ? 'delay' : a.command,
      delaySec:
        a.type === 'delay'
          ? Math.max(1, Math.round((a.delay_ms ?? 60000) / 1000))
          : 60,
      fanMode: a.command === 'fan' ? (a.payload?.mode ?? 1) : 1,
      buzzerValue: a.command === 'buzzer' ? (a.payload?.value ?? 1) : 1,
      wsColor: a.command === 'ws2812' ? ruleActionColor(a) : '#ff0000'
    }))
    if (!form.actions.length) form.actions = [emptyAction()]
    form.enabled = !!row.enabled
  } else {
    resetForm()
  }
  dialogVisible.value = true
}

function addCondition() {
  form.conditions.push(emptyCondition())
}

function addAction() {
  form.actions.push(emptyAction())
}

function buildConditions() {
  const items = form.conditions
    .filter((c) => c.device && c.metric && c.operator && c.value !== '')
    .map((c) => ({
      type: 'metric',
      device: c.device,
      metric: c.metric,
      operator: c.operator,
      value: typeof c.value === 'number' ? c.value : Number(c.value)
    }))
  const key = form.conditionLogic === 'any' ? 'any' : 'all'
  return { [key]: items }
}

function buildActions() {
  return form.actions
    .map(buildRuleAction)
    .filter(Boolean)
}

async function save() {
  if (!form.name) {
    ElMessage.warning('请填写规则名称')
    return
  }
  if (!form.gatewayId) {
    ElMessage.warning('请选择目标网关')
    return
  }
  const conditions = buildConditions()
  const condKey = form.conditionLogic === 'any' ? 'any' : 'all'
  if (!conditions[condKey] || !conditions[condKey].length) {
    ElMessage.warning('请至少填写一个有效条件')
    return
  }
  const actions = buildActions()
  if (!actions.length) {
    ElMessage.warning('请至少填写一个有效动作')
    return
  }
  const firmwareBytes = firmwareRuleSize({
    gatewayId: form.gatewayId,
    priority: form.priority ?? 0,
    scope: form.scope,
    target: form.target || form.gatewayId,
    enabled: form.enabled,
    conditions,
    actions
  })
  if (firmwareBytes > FIRMWARE_RULE_MAX_BYTES) {
    ElMessage.error(
      `固件规则约 ${firmwareBytes} B，超过网关 ${FIRMWARE_RULE_MAX_BYTES} B 上限，请减少条件或动作`
    )
    return
  }

  const payload = {
    gateway_id: form.gatewayId,
    name: form.name,
    priority: form.priority ?? 0,
    scope: form.scope,
    target: form.target || form.gatewayId,
    conditions,
    actions,
    enabled: form.enabled
  }

  saving.value = true
  try {
    if (editing.value) {
      await updateRule(editing.value.ruleId, payload)
      ElMessage.success('规则已更新')
    } else {
      await createRule(payload)
      ElMessage.success('规则已创建')
    }
    dialogVisible.value = false
    load()
  } finally {
    saving.value = false
  }
}

async function toggle(row, val) {
  row._toggling = true
  try {
    if (val) {
      await enableRule(row.ruleId)
      ElMessage.success('规则已启用')
    } else {
      await disableRule(row.ruleId)
      ElMessage.success('规则已停用')
    }
    load()
  } catch (e) {
    load()
  } finally {
    row._toggling = false
  }
}

async function remove(row) {
  await ElMessageBox.confirm(`确认删除规则「${row.name}」？`, '提示', { type: 'warning' })
  await deleteRule(row.ruleId)
  ElMessage.success('已删除')
  load()
}

onMounted(() => {
  loadAll()
  loadDevices()
})
</script>

<style scoped>
.card-header {
  display: flex;
  justify-content: space-between;
  align-items: center;
}
.section-title {
  font-size: 15px;
  font-weight: 600;
  color: var(--iot-text);
}
.cond-row {
  display: flex;
  align-items: center;
  gap: 8px;
  margin-bottom: 8px;
}
.executions-card {
  margin-top: 16px;
}
.empty-hint {
  padding: 16px 0;
  text-align: center;
  color: var(--iot-text-secondary, #909399);
  font-size: 13px;
}
.pager {
  display: flex;
  align-items: center;
  justify-content: flex-end;
  gap: 8px;
  margin-top: 12px;
  font-size: 13px;
  color: var(--iot-text-secondary, #909399);
}
.rule-size-hint {
  margin-top: 6px;
  font-size: 12px;
  color: var(--iot-text-secondary, #909399);
}
.rule-size-hint.over-limit {
  color: #f56c6c;
  font-weight: 600;
}
.snapshot {
  margin: 0;
  padding: 10px;
  max-height: 180px;
  overflow: auto;
  background: var(--iot-bg-soft, #f5f7fa);
  border-radius: 4px;
  font-size: 12px;
  line-height: 1.5;
  white-space: pre-wrap;
  word-break: break-all;
}
</style>
