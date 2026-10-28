<template>
  <div class="login-page">
    <div class="glow glow-1"></div>
    <div class="glow glow-2"></div>

    <div class="login-card">
      <div class="brand">
        <div class="brand-mark">
          <el-icon :size="22"><HomeFilled /></el-icon>
        </div>
        <h1 class="title">IoT-Home</h1>
        <p class="subtitle">智能家居管理平台</p>
      </div>

      <el-form ref="formRef" :model="form" :rules="rules" label-position="top" @submit.prevent="handleLogin">
        <el-form-item label="用户名" prop="username">
          <el-input v-model="form.username" placeholder="请输入用户名" :prefix-icon="User" size="large" />
        </el-form-item>
        <el-form-item label="密码" prop="password">
          <el-input
            v-model="form.password"
            type="password"
            placeholder="请输入密码"
            show-password
            :prefix-icon="Lock"
            size="large"
            @keyup.enter="handleLogin"
          />
        </el-form-item>
        <el-button type="primary" class="login-btn" :loading="loading" @click="handleLogin">
          登 录
        </el-button>
      </el-form>
      <p class="tip">默认账号 admin / admin123</p>
    </div>
  </div>
</template>

<script setup>
import { ref, reactive } from 'vue'
import { useRouter } from 'vue-router'
import { ElMessage } from 'element-plus'
import { User, Lock } from '@element-plus/icons-vue'
import { useAuthStore } from '../stores/auth'

const router = useRouter()
const auth = useAuthStore()
const formRef = ref()
const loading = ref(false)

const form = reactive({
  username: 'admin',
  password: ''
})

const rules = {
  username: [{ required: true, message: '请输入用户名', trigger: 'blur' }],
  password: [{ required: true, message: '请输入密码', trigger: 'blur' }]
}

async function handleLogin() {
  await formRef.value.validate()
  loading.value = true
  try {
    await auth.login(form.username, form.password)
    ElMessage.success('登录成功')
    router.push('/dashboard')
  } finally {
    loading.value = false
  }
}
</script>

<style scoped>
.login-page {
  position: relative;
  height: 100%;
  display: flex;
  align-items: center;
  justify-content: center;
  overflow: hidden;
  background:
    radial-gradient(1000px 600px at 70% -10%, rgba(59, 91, 219, 0.25), transparent 60%),
    linear-gradient(160deg, #0c101c 0%, #141a2a 60%, #0f1420 100%);
}

.glow {
  position: absolute;
  border-radius: 50%;
  filter: blur(80px);
  opacity: 0.35;
  pointer-events: none;
}

.glow-1 {
  width: 420px;
  height: 420px;
  left: -120px;
  bottom: -100px;
  background: #3b5bdb;
}

.glow-2 {
  width: 320px;
  height: 320px;
  right: -80px;
  top: -80px;
  background: #12b886;
  opacity: 0.18;
}

.login-card {
  position: relative;
  z-index: 1;
  width: 400px;
  padding: 40px 36px 28px;
  border-radius: 16px;
  background: rgba(255, 255, 255, 0.06);
  border: 1px solid rgba(255, 255, 255, 0.1);
  backdrop-filter: blur(20px);
  -webkit-backdrop-filter: blur(20px);
  box-shadow: 0 24px 80px rgba(0, 0, 0, 0.4);
}

.brand {
  text-align: center;
  margin-bottom: 28px;
}

.brand-mark {
  width: 52px;
  height: 52px;
  margin: 0 auto 14px;
  display: flex;
  align-items: center;
  justify-content: center;
  border-radius: 14px;
  color: #fff;
  background: linear-gradient(135deg, #4c6ef5, #3b5bdb);
  box-shadow: 0 8px 24px rgba(59, 91, 219, 0.5);
}

.title {
  color: #fff;
  font-size: 24px;
  font-weight: 700;
  letter-spacing: 0.5px;
}

.subtitle {
  color: rgba(255, 255, 255, 0.5);
  font-size: 13px;
  margin-top: 6px;
}

.login-card :deep(.el-form-item__label) {
  color: rgba(255, 255, 255, 0.75);
}

.login-card :deep(.el-input__wrapper) {
  background: rgba(255, 255, 255, 0.08);
  border-radius: 10px;
  box-shadow: 0 0 0 1px rgba(255, 255, 255, 0.12) inset;
}

.login-card :deep(.el-input__wrapper.is-focus) {
  box-shadow: 0 0 0 1px var(--iot-primary) inset, 0 0 0 3px rgba(59, 91, 219, 0.25);
}

.login-card :deep(.el-input__inner) {
  color: #fff;
}

.login-card :deep(.el-input__inner::placeholder) {
  color: rgba(255, 255, 255, 0.35);
}

.login-btn {
  width: 100%;
  margin-top: 8px;
  height: 42px;
  border-radius: 10px;
  font-size: 15px;
  letter-spacing: 4px;
  background: linear-gradient(135deg, #4c6ef5, #3b5bdb);
  border: none;
}

.login-btn:hover {
  background: linear-gradient(135deg, #5c7cfa, #4c6ef5);
}

.tip {
  margin-top: 16px;
  text-align: center;
  color: rgba(255, 255, 255, 0.35);
  font-size: 12px;
}
</style>
