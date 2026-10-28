<template>
  <el-card shadow="never">
    <template #header>
      <div class="card-header">
        <span class="section-title">场景联动规则</span>
        <el-button type="primary" @click="openDialog()">新增规则</el-button>
      </div>
    </template>

    <el-table :data="scenes" v-loading="loading" stripe>
      <el-table-column prop="name" label="规则名称" min-width="120" />
      <el-table-column prop="trigger" label="触发条件" min-width="180" />
      <el-table-column prop="action" label="执行动作" min-width="180" />
      <el-table-column prop="enabled" label="启用" width="80">
        <template #default="{ row }">
          <el-tag :type="row.enabled ? 'success' : 'info'">{{ row.enabled ? '是' : '否' }}</el-tag>
        </template>
      </el-table-column>
      <el-table-column label="操作" width="160">
        <template #default="{ row }">
          <el-button link type="primary" @click="openDialog(row)">编辑</el-button>
          <el-button link type="danger" @click="remove(row)">删除</el-button>
        </template>
      </el-table-column>
    </el-table>

    <el-dialog v-model="dialogVisible" :title="editing ? '编辑规则' : '新增规则'" width="520px">
      <el-form :model="form" label-width="90px">
        <el-form-item label="规则名称">
          <el-input v-model="form.name" placeholder="例如：温度过高开风扇" />
        </el-form-item>
        <el-form-item label="触发条件">
          <el-input v-model="form.trigger" placeholder="例如：温度 > 32 持续 60s" />
        </el-form-item>
        <el-form-item label="执行动作">
          <el-input v-model="form.action" placeholder="例如：打开继电器 / 下发命令" />
        </el-form-item>
        <el-form-item label="是否启用">
          <el-switch v-model="form.enabled" />
        </el-form-item>
      </el-form>
      <template #footer>
        <el-button @click="dialogVisible = false">取消</el-button>
        <el-button type="primary" :loading="saving" @click="save">保存</el-button>
      </template>
    </el-dialog>
  </el-card>
</template>

<script setup>
import { ref, onMounted } from 'vue'
import { ElMessage, ElMessageBox } from 'element-plus'
import { listScenes, createScene, updateScene, deleteScene } from '../api'

const scenes = ref([])
const loading = ref(false)
const dialogVisible = ref(false)
const editing = ref(null)
const saving = ref(false)

const form = ref({
  name: '',
  trigger: '',
  action: '',
  enabled: true
})

async function load() {
  loading.value = true
  try {
    scenes.value = await listScenes()
  } finally {
    loading.value = false
  }
}

function openDialog(row) {
  editing.value = row || null
  form.value = row
    ? { ...row }
    : { name: '', trigger: '', action: '', enabled: true }
  dialogVisible.value = true
}

async function save() {
  saving.value = true
  try {
    if (editing.value) {
      await updateScene(editing.value.id, form.value)
      ElMessage.success('规则已更新')
    } else {
      await createScene(form.value)
      ElMessage.success('规则已创建')
    }
    dialogVisible.value = false
    load()
  } finally {
    saving.value = false
  }
}

async function remove(row) {
  await ElMessageBox.confirm(`确认删除规则「${row.name}」？`, '提示', { type: 'warning' })
  await deleteScene(row.id)
  ElMessage.success('已删除')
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
