<template>
  <div>
    <el-row :gutter="16">
      <el-col :span="6" v-for="card in cards" :key="card.label">
        <el-card shadow="hover" class="stat-card">
          <div class="stat">
            <div class="stat-icon" :style="{ background: card.color }">
              <el-icon :size="22"><component :is="card.icon" /></el-icon>
            </div>
            <div class="stat-info">
              <div class="stat-value">{{ card.value }}</div>
              <div class="stat-label">{{ card.label }}</div>
            </div>
          </div>
        </el-card>
      </el-col>
    </el-row>

    <el-card class="table-card" shadow="never">
      <template #header>
        <div class="card-header">
          <span class="section-title">设备列表</span>
          <el-button type="primary" size="small" @click="load">刷新</el-button>
        </div>
      </template>
      <el-table :data="devices" v-loading="loading" stripe>
        <el-table-column prop="id" label="设备ID" min-width="120" />
        <el-table-column label="名称" min-width="120">
          <template #default="{ row }">{{ displayName(row) }}</template>
        </el-table-column>
        <el-table-column prop="status" label="状态" width="100">
          <template #default="{ row }">
            <el-tag :type="row.status === 'online' ? 'success' : 'info'" effect="light">
              {{ row.status === 'online' ? '在线' : '离线' }}
            </el-tag>
          </template>
        </el-table-column>
        <el-table-column prop="lastSeen" label="最后上报" min-width="160" />
        <el-table-column label="操作" width="160">
          <template #default="{ row }">
          <el-button link type="primary" @click="$router.push(`/history?device=${row.id}`)">
              历史曲线
            </el-button>
          <el-button link type="success" @click="$router.push(`/control?device=${row.id}`)">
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
import { displayName } from '../utils/device'

const devices = ref([])
const loading = ref(false)

const onlineCount = computed(() => devices.value.filter((d) => d.status === 'online').length)
const offlineCount = computed(() => devices.value.length - onlineCount.value)
const cards = computed(() => [
  { label: '设备总数', value: devices.value.length, icon: 'Cpu', color: 'linear-gradient(135deg,#4c6ef5,#3b5bdb)' },
  { label: '在线设备', value: onlineCount.value, icon: 'CircleCheck', color: 'linear-gradient(135deg,#12b886,#0ca678)' },
  { label: '离线设备', value: offlineCount.value, icon: 'CircleClose', color: 'linear-gradient(135deg,#adb5bd,#868e96)' },
  { label: '场景规则', value: '-', icon: 'Connection', color: 'linear-gradient(135deg,#f59f00,#f76707)' }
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
.stat-card {
  border-radius: 14px;
}

.stat-card:hover {
  transform: translateY(-2px);
}

.stat {
  display: flex;
  align-items: center;
  gap: 14px;
  padding: 4px 0;
}

.stat-icon {
  width: 46px;
  height: 46px;
  display: flex;
  align-items: center;
  justify-content: center;
  border-radius: 12px;
  color: #fff;
  box-shadow: 0 4px 12px rgba(16, 24, 40, 0.12);
}

.stat-info {
  display: flex;
  flex-direction: column;
}

.stat-value {
  font-size: 26px;
  font-weight: 700;
  color: var(--iot-text);
  line-height: 1.2;
}

.stat-label {
  color: var(--iot-text-secondary);
  font-size: 13px;
  margin-top: 2px;
}

.table-card {
  margin-top: 16px;
}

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
</style>
