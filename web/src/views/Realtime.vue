<template>
  <el-card shadow="never">
    <template #header>
      <div class="card-header">
        <span class="section-title">实时数据</span>
        <div>
          <el-select v-model="deviceId" placeholder="选择设备" style="width: 200px; margin-right: 8px" @change="load">
          <el-option v-for="d in devices" :key="d.id" :label="`${displayName(d)} (${d.id})`" :value="d.id" />
          </el-select>
          <el-button type="primary" @click="load">刷新</el-button>
        </div>
      </div>
    </template>

    <el-empty v-if="!deviceId" description="请先选择设备" />

    <div v-else>
      <el-descriptions :column="3" border v-loading="loading">
        <el-descriptions-item v-for="m in metrics" :key="m.metric" :label="m.label">
          {{ m.value ?? '-' }} {{ m.unit || '' }}
        </el-descriptions-item>
      </el-descriptions>

      <div ref="chartRef" class="chart"></div>
    </div>
  </el-card>
</template>

<script setup>
import { ref, onMounted, onBeforeUnmount, nextTick } from 'vue'
import * as echarts from 'echarts'
import { listDevices, getTelemetry } from '../api'
import { displayName } from '../utils/device'

const devices = ref([])
const deviceId = ref('')
const metrics = ref([])
const loading = ref(false)
const chartRef = ref()
let chart = null

// 常见遥测指标展示名
const metricLabels = {
  temperature: '温度',
  humidity: '湿度',
  illuminance: '光照',
  eCO2: 'eCO2',
  tvoc: 'TVOC',
  pressure: '气压',
  distance: '距离',
  presence: '人体存在'
}

async function loadDevices() {
  devices.value = await listDevices()
  if (devices.value.length > 0 && !deviceId.value) {
    deviceId.value = devices.value[0].id
    load()
  }
}

async function load() {
  if (!deviceId.value) return
  loading.value = true
  try {
    const to = new Date()
    const from = new Date(to.getTime() - 10 * 60 * 1000) // 最近10分钟
    const list = await getTelemetry(deviceId.value, {
      from: from.toISOString(),
      to: to.toISOString(),
      limit: 500
    })
    renderChart(list)
  } finally {
    loading.value = false
  }
}

function renderChart(list) {
  if (!chartRef.value) return
  if (!chart) {
    chart = echarts.init(chartRef.value)
  }
  const metricSet = new Map()
  for (const item of list) {
    if (!metricSet.has(item.metric)) metricSet.set(item.metric, [])
    metricSet.get(item.metric).push([new Date(item.ts).getTime(), item.value])
  }
  const series = []
  const legend = []
  for (const [metric, points] of metricSet) {
    legend.push(metricLabels[metric] || metric)
    series.push({
      name: metricLabels[metric] || metric,
      type: 'line',
      showSymbol: false,
      smooth: true,
      data: points
    })
  }
  metrics.value = [...metricSet.entries()].map(([metric, points]) => ({
    metric,
    label: metricLabels[metric] || metric,
    value: points.length ? points[points.length - 1][1] : null,
    unit: ''
  }))
  chart.setOption({
    color: ['#3b5bdb', '#12b886', '#f59f00', '#7048e8', '#fa5252', '#15aabf'],
    tooltip: { trigger: 'axis' },
    legend: { data: legend },
    grid: { left: 50, right: 30, top: 40, bottom: 40 },
    xAxis: { type: 'time' },
    yAxis: { type: 'value' },
    series
  }, true)
}

function resize() {
  chart && chart.resize()
}

onMounted(async () => {
  await loadDevices()
  window.addEventListener('resize', resize)
})

onBeforeUnmount(() => {
  window.removeEventListener('resize', resize)
  chart && chart.dispose()
})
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
.chart {
  height: 420px;
  margin-top: 16px;
}
</style>
