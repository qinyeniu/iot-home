<template>
  <el-card shadow="never">
    <template #header>
      <div class="card-header">
        <span class="section-title">告警日志</span>
        <el-button type="primary" size="small" @click="load">刷新</el-button>
      </div>
    </template>

    <el-table :data="alerts" v-loading="loading" stripe>
      <el-table-column prop="id" label="ID" width="80" />
      <el-table-column prop="deviceId" label="设备ID" min-width="120" />
      <el-table-column prop="type" label="告警类型" min-width="120" />
      <el-table-column prop="message" label="告警内容" min-width="200" />
      <el-table-column prop="level" label="级别" width="100">
        <template #default="{ row }">
          <el-tag :type="levelType(row.level)">{{ row.level }}</el-tag>
        </template>
      </el-table-column>
      <el-table-column prop="createdAt" label="时间" min-width="160" />
      <el-table-column prop="acknowledged" label="已确认" width="100">
        <template #default="{ row }">
          <el-tag :type="row.acknowledged ? 'success' : 'warning'">
            {{ row.acknowledged ? '是' : '否' }}
          </el-tag>
        </template>
      </el-table-column>
      <el-table-column label="操作" width="120">
        <template #default="{ row }">
          <el-button v-if="!row.acknowledged" link type="primary" @click="ack(row)">确认</el-button>
        </template>
      </el-table-column>
    </el-table>
  </el-card>
</template>

<script setup>
import { ref, onMounted } from 'vue'
import { ElMessage } from 'element-plus'
import { listAlerts, ackAlert } from '../api'

const alerts = ref([])
const loading = ref(false)

function levelType(level) {
  const map = {
    critical: 'danger',
    warning: 'warning',
    info: 'info'
  }
  return map[level] || 'info'
}

async function load() {
  loading.value = true
  try {
    alerts.value = await listAlerts()
  } finally {
    loading.value = false
  }
}

async function ack(row) {
  await ackAlert(row.id)
  ElMessage.success('已确认')
  load()
}

onMounted(load)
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
