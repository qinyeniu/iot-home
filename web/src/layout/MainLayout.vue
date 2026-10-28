<template>
  <el-container class="layout">
    <el-aside width="232px" class="aside">
      <div class="brand">
        <div class="brand-mark">
          <el-icon :size="20"><HomeFilled /></el-icon>
        </div>
        <div class="brand-text">
          <span class="brand-name">IoT-Home</span>
          <span class="brand-sub">智能家居平台</span>
        </div>
      </div>
      <el-menu
        :default-active="$route.path"
        router
        class="side-menu"
        background-color="transparent"
        text-color="rgba(255,255,255,0.68)"
        active-text-color="#ffffff"
      >
        <el-menu-item index="/dashboard">
          <el-icon><Odometer /></el-icon>
          <span>设备总览</span>
        </el-menu-item>
        <el-menu-item index="/realtime">
          <el-icon><DataLine /></el-icon>
          <span>实时数据</span>
        </el-menu-item>
        <el-menu-item index="/history">
          <el-icon><TrendCharts /></el-icon>
          <span>历史曲线</span>
        </el-menu-item>
        <el-menu-item index="/control">
          <el-icon><SwitchButton /></el-icon>
          <span>设备控制</span>
        </el-menu-item>
        <el-menu-item index="/scenes">
          <el-icon><Connection /></el-icon>
          <span>场景规则</span>
        </el-menu-item>
        <el-menu-item index="/rules">
          <el-icon><MagicStick /></el-icon>
          <span>规则引擎</span>
        </el-menu-item>
        <el-menu-item index="/alerts">
          <el-icon><Bell /></el-icon>
          <span>告警日志</span>
        </el-menu-item>
      </el-menu>

      <div class="aside-footer">
        <div class="status-dot"></div>
        <span>本地服务运行中</span>
      </div>
    </el-aside>

    <el-container>
      <el-header class="header">
        <span class="page-title">{{ $route.meta.title || '' }}</span>
        <el-dropdown @command="handleCommand">
          <span class="user-info">
            <el-avatar :size="28" class="avatar">{{ (auth.username || 'U')[0].toUpperCase() }}</el-avatar>
            <span>{{ auth.username || '未登录' }}</span>
            <el-icon><ArrowDown /></el-icon>
          </span>
          <template #dropdown>
            <el-dropdown-menu>
              <el-dropdown-item command="logout">退出登录</el-dropdown-item>
            </el-dropdown-menu>
          </template>
        </el-dropdown>
      </el-header>
      <el-main class="main">
        <router-view />
      </el-main>
    </el-container>
  </el-container>
</template>

<script setup>
import { useRouter } from 'vue-router'
import { useAuthStore } from '../stores/auth'

const router = useRouter()
const auth = useAuthStore()

function handleCommand(command) {
  if (command === 'logout') {
    auth.logout()
    router.push('/login')
  }
}
</script>

<style scoped>
.layout {
  height: 100%;
}

/* ===== 侧边栏 ===== */
.aside {
  display: flex;
  flex-direction: column;
  background:
    radial-gradient(1200px 600px at -20% -10%, rgba(59, 91, 219, 0.35), transparent 60%),
    linear-gradient(180deg, #141a2a 0%, #0f1420 100%);
  border-right: 1px solid rgba(255, 255, 255, 0.06);
}

.brand {
  display: flex;
  align-items: center;
  gap: 10px;
  padding: 20px 20px 18px;
}

.brand-mark {
  width: 38px;
  height: 38px;
  display: flex;
  align-items: center;
  justify-content: center;
  border-radius: 10px;
  color: #fff;
  background: linear-gradient(135deg, #4c6ef5 0%, #3b5bdb 100%);
  box-shadow: 0 4px 14px rgba(59, 91, 219, 0.4);
}

.brand-text {
  display: flex;
  flex-direction: column;
  line-height: 1.2;
}

.brand-name {
  color: #fff;
  font-size: 17px;
  font-weight: 700;
  letter-spacing: 0.3px;
}

.brand-sub {
  color: rgba(255, 255, 255, 0.45);
  font-size: 11px;
  margin-top: 3px;
}

.side-menu {
  flex: 1;
  padding: 8px 12px;
}

.side-menu .el-menu-item {
  height: 44px;
  line-height: 44px;
  border-radius: 8px;
  margin-bottom: 4px;
  transition: background 0.2s ease, color 0.2s ease;
}

.side-menu .el-menu-item:hover {
  background: rgba(255, 255, 255, 0.06) !important;
}

.side-menu .el-menu-item.is-active {
  background: linear-gradient(90deg, rgba(59, 91, 219, 0.9) 0%, rgba(59, 91, 219, 0.6) 100%) !important;
  box-shadow: 0 4px 12px rgba(59, 91, 219, 0.3);
}

.aside-footer {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 14px 20px;
  color: rgba(255, 255, 255, 0.4);
  font-size: 12px;
  border-top: 1px solid rgba(255, 255, 255, 0.06);
}

.status-dot {
  width: 7px;
  height: 7px;
  border-radius: 50%;
  background: #12b886;
  box-shadow: 0 0 8px rgba(18, 184, 134, 0.7);
}

/* ===== 头部 ===== */
.header {
  display: flex;
  align-items: center;
  justify-content: space-between;
  background: rgba(255, 255, 255, 0.82);
  backdrop-filter: blur(12px);
  -webkit-backdrop-filter: blur(12px);
  border-bottom: 1px solid var(--iot-border);
}

.page-title {
  font-size: 16px;
  font-weight: 600;
  color: var(--iot-text);
}

.user-info {
  display: flex;
  align-items: center;
  gap: 8px;
  cursor: pointer;
  color: var(--iot-text);
}

.avatar {
  background: linear-gradient(135deg, #4c6ef5, #3b5bdb);
  color: #fff;
  font-size: 13px;
  font-weight: 600;
}

/* ===== 主区 ===== */
.main {
  background:
    radial-gradient(1000px 400px at 100% 0%, rgba(59, 91, 219, 0.04), transparent 60%),
    var(--iot-bg);
}
</style>
