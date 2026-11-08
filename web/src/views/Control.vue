<template>
  <el-card shadow="never">
    <template #header>
      <div class="card-header">
        <span class="section-title">设备控制面板</span>
        <el-select v-model="deviceId" placeholder="选择设备" style="width: 220px" @change="loadStatus">
          <el-option v-for="d in validDevices" :key="d.id" :label="`${displayName(d)} (${d.id})`" :value="d.id" />
        </el-select>
      </div>
    </template>

    <el-empty v-if="!deviceId" description="请先选择设备" />

    <template v-else>
      <el-alert
        :title="`当前设备：${deviceId}（${deviceStatus}）`"
        :type="isOnline ? 'success' : 'info'"
        :closable="false"
        style="margin-bottom: 16px"
      />

      <el-form label-width="120px" style="max-width: 600px">
        <el-form-item label="命令类型">
          <el-select v-model="commandType" style="width: 100%">
            <el-option label="开关控制 (switch)" value="switch" />
            <el-option label="自定义命令 (custom)" value="custom" />
          </el-select>
        </el-form-item>
        <el-form-item v-if="commandType === 'switch'" label="开关状态">
          <el-switch v-model="switchOn" active-text="开" inactive-text="关" />
        </el-form-item>
        <el-form-item v-if="commandType === 'custom'" label="自定义命令">
          <el-input v-model="customCommand" :placeholder="customPlaceholder" />
        </el-form-item>
        <el-form-item>
          <el-button type="primary" :loading="sending" @click="send">
            下发命令
          </el-button>
        </el-form-item>
      </el-form>

      <el-timeline v-if="ackList.length">
        <el-timeline-item
          v-for="(ack, i) in ackList"
          :key="i"
          :timestamp="ack.time"
          :type="ack.success ? 'success' : 'danger'"
        >
          {{ ack.message }}
        </el-timeline-item>
      </el-timeline>
    </template>
  </el-card>
</template>

<script setup>
import { ref, computed, onMounted } from 'vue'
import { ElMessage } from 'element-plus'
import { listDevices, sendCommand } from '../api'
import { displayName, isValidDevice } from '../utils/device'

const devices = ref([])

const validDevices = computed(() => devices.value.filter(isValidDevice))
const deviceId = ref('')
const commandType = ref('switch')
const switchOn = ref(true)
const customCommand = ref('')
const customPlaceholder = '例如: {"command":"toggle","payload":{}}'
const sending = ref(false)
const ackList = ref([])
const status = ref('')

const isOnline = computed(() => status.value === 'online')
const deviceStatus = computed(() => (isOnline.value ? '在线' : '离线'))

async function loadDevices() {
  devices.value = await listDevices()
  const query = new URLSearchParams(location.search)
  const fromQuery = query.get('device')
  if (fromQuery) {
    deviceId.value = fromQuery
  } else if (validDevices.value.length > 0) {
    const preferred = validDevices.value.find((d) => d.id.endsWith('-zb-c49d'))
      || validDevices.value.find((d) => d.type !== 'gateway')
      || validDevices.value[0]
    deviceId.value = preferred.id
  }
  loadStatus()
}

async function loadStatus() {
  const d = devices.value.find((x) => x.id === deviceId.value)
  status.value = d ? d.status : ''
}

async function send() {
  if (!deviceId.value) return
  sending.value = true
  try {
    let request
    if (commandType.value === 'switch') {
      request = {
        command: switchOn.value ? 'on' : 'off',
        payload: {}
      }
    } else {
      try {
        const parsed = JSON.parse(customCommand.value || '{}')
        if (typeof parsed.command !== 'string' || !parsed.command.trim()) {
          ElMessage.error('自定义命令必须包含非空 command 字段')
          return
        }
        request = {
          command: parsed.command.trim(),
          payload: parsed.payload || {}
        }
      } catch (e) {
        ElMessage.error('自定义命令不是合法 JSON')
        return
      }
    }
    const res = await sendCommand(deviceId.value, request)
    const success = !!(
      res &&
      (
        res.ack === true ||
        ['sent', 'accepted', 'acknowledged'].includes(res.status) ||
        res.commandId ||
        res.id
      )
    )
    const commandId = res?.commandId || res?.id
    ackList.value.unshift({
      time: new Date().toLocaleString(),
      success,
      message: success
        ? `命令已下发，commandId=${commandId || '-'}`
        : `命令下发失败：${JSON.stringify(res)}`
    })
    if (success) {
      ElMessage.success('命令已下发')
    } else {
      ElMessage.warning('命令已提交，等待设备 ACK')
    }
  } finally {
    sending.value = false
  }
}

onMounted(loadDevices)
</script>

<style scoped>
.card-header {
.section-title {
  font-size: 15px;
  font-weight: 600;
  color: var(--iot-text);
}
  display: flex;
  justify-content: space-between;
  align-items: center;
}
</style>
