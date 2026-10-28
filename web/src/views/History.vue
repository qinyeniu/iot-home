<template>
  <el-card shadow="never">
    <template #header>
      <div class="card-header">
        <span class="section-title">历史曲线</span>
        <div class="filters">
          <el-select v-model="deviceId" placeholder="选择节点" style="width: 220px" @change="load">
            <el-option v-for="d in validDevices" :key="d.id" :label="`${displayName(d)} (${d.id})`" :value="d.id" />
          </el-select>
          <el-date-picker
            v-model="range"
            type="datetimerange"
            range-separator="至"
            start-placeholder="开始时间"
            end-placeholder="结束时间"
            :default-time="[new Date(2000, 1, 1, 0, 0, 0), new Date(2000, 1, 1, 23, 59, 59)]"
            style="width: 380px"
          />
          <el-button type="primary" @click="load">查询</el-button>
        </div>
      </div>
    </template>

    <el-empty v-if="!deviceId" description="请先选择设备" />

    <template v-else>
      <div class="metric-checkboxes" v-if="availableMetrics.length">
        <el-checkbox-group v-model="selectedMetrics">
          <el-checkbox v-for="m in availableMetrics" :key="m" :label="m">
            {{ metricLabels[m] || m }}
          </el-checkbox>
        </el-checkbox-group>
      </div>
      <div ref="chartRef" class="chart" v-loading="loading"></div>
      <el-empty v-if="!loading && !hasData" description="所选时间范围内暂无数据（设备可能离线）" />
    </template>
  </el-card>
</template>

<script setup>
import { ref, computed, onMounted, onBeforeUnmount } from 'vue'
import * as echarts from 'echarts'
import { listDevices, getTelemetry } from '../api'
import { displayName, isValidDevice } from '../utils/device'

const devices = ref([])
const deviceId = ref('')
const range = ref([
  new Date(Date.now() - 7 * 24 * 60 * 60 * 1000),
  new Date()
])
const availableMetrics = ref([])
const selectedMetrics = ref([])
const loading = ref(false)
const hasData = ref(false)
const chartRef = ref()
let chart = null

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

const validDevices = computed(() => devices.value.filter(isValidDevice))

async function loadDevices() {
  devices.value = await listDevices()
  const query = new URLSearchParams(location.search)
  const fromQuery = query.get('device')
  if (fromQuery) {
    deviceId.value = fromQuery
  } else if (validDevices.value.length > 0) {
    // 优先选择有数据的最新节点（zb-82cb）
    const preferred = validDevices.value.find((d) => d.id.includes('zb-82cb'))
    deviceId.value = (preferred || validDevices.value[0]).id
  }
  if (deviceId.value) load()
}

async function load() {
  if (!deviceId.value) return
  loading.value = true
  hasData.value = false
  try {
    const [from, to] = range.value || [new Date(Date.now() - 7 * 86400000), new Date()]
    const list = await getTelemetry(deviceId.value, {
      from: from.toISOString(),
      to: to.toISOString(),
      limit: 5000
    })
    const metricSet = new Map()
    for (const item of list) {
      if (!metricSet.has(item.metric)) metricSet.set(item.metric, [])
      metricSet.get(item.metric).push([new Date(item.ts).getTime(), item.value])
    }
    hasData.value = list.length > 0
    availableMetrics.value = [...metricSet.keys()]
    if (selectedMetrics.value.length === 0) {
      selectedMetrics.value = [...metricSet.keys()].slice(0, 4)
    }
    renderChart(metricSet)
  } finally {
    loading.value = false
  }
}

function renderChart(metricSet) {
  if (!chartRef.value) return
  if (!chart) chart = echarts.init(chartRef.value)
  const series = []
  const legend = []
  for (const metric of selectedMetrics.value) {
    const points = metricSet.get(metric) || []
    legend.push(metricLabels[metric] || metric)
    series.push({
      name: metricLabels[metric] || metric,
      type: 'line',
      showSymbol: false,
      smooth: true,
      data: points
    })
  }
  chart.setOption({
    color: ['#3b5bdb', '#12b886', '#f59f00', '#7048e8', '#fa5252', '#15aabf'],
    tooltip: { trigger: 'axis' },
    legend: { data: legend },
    grid: { left: 60, right: 30, top: 40, bottom: 40 },
    xAxis: { type: 'time' },
    yAxis: { type: 'value' },
    dataZoom: [{ type: 'inside' }, { type: 'slider' }],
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
  display: flex;
  justify-content: space-between;
  align-items: center;
  flex-wrap: wrap;
  gap: 8px;
}
.section-title {
  font-size: 15px;
  font-weight: 600;
  color: var(--iot-text);
}
.filters {
  display: flex;
  gap: 8px;
  align-items: center;
}
.metric-checkboxes {
  margin-bottom: 12px;
}
.chart {
  height: 480px;
}
</style>
