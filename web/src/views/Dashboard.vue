<template>
  <div>
    <el-row :gutter="16">
      <el-col :span="6" v-for="card in cards" :key="card.label">
        <el-card shadow="hover">
          <div class="stat">
            <div class="stat-label">{{ card.label }}</div>
            <div class="stat-value">{{ card.value }}</div>
          </div>
        </el-card>
      </el-col>
    </el-row>

    <el-card class="table-card" shadow="never">
      <template #header>
        <div class="card-header">
          <span>设备列表</span>
          <el-button type="primary" size="small" @click="load">刷新</el-button>
        </div>
      </template>
      <el-table :data="devices" v-loading="loading" stripe>
        <el-table-column prop="deviceId" label="设备ID" min-width="120" />
        <el-table-column prop="name" label="名称" min-width="120" />
        <el-table-column prop="status" label="状态" width="100">
          <template #default="{ row }">
            <el-tag :type="row.status === 'online' ? 'success' : 'info'">
              {{ row.status === 'online' ? '在线' : '离线' }}
            </el-tag>
          </template>
        </el-table-column>
        <el-table-column prop="lastSeen" label="最后上报" min-width="160" />
        <el-table-column label="操作" width="160">
          <template #default="{ row }">
            <el-button link type="primary" @click="$router.push(`/history?device=${row.deviceId}`)">
              历史曲线
            </el-button>
            <el-button link type="success" @click="$router.push(`/control?device=${row.deviceId}`)">
              控制
            </el-button>
          </template>
        </el-table-column>
      </el-table>
    </el-card>
  </div>
</template>

<script setup>
import { ref, computed, onMounted } from 'vue'
import { listDevices } from '../api'

const devices = ref([])
const loading = ref(false)

const onlineCount = computed(() => devices.value.filter((d) => d.status === 'online').length)
const offlineCount = computed(() => devices.value.length - onlineCount.value)
const cards = computed(() => [
  { label: '设备总数', value: devices.value.length },
  { label: '在线设备', value: onlineCount.value },
  { label: '离线设备', value: offlineCount.value },
  { label: '场景规则', value: '-' }
])

async function load() {
  loading.value = true
  try {
    devices.value = await listDevices()
  } finally {
    loading.value = false
  }
}

onMounted(load)
</script>

<style scoped>
.stat {
  text-align: center;
  padding: 8px 0;
}
.stat-label {
  color: #909399;
  font-size: 14px;
}
.stat-value {
  font-size: 28px;
  font-weight: 700;
  margin-top: 8px;
  color: #303133;
}
.table-card {
  margin-top: 16px;
}
.card-header {
  display: flex;
  justify-content: space-between;
  align-items: center;
}
</style>
