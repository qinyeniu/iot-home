# IoT-Home Web 前端

Vue3 + Vite + Pinia + Vue Router + Element Plus + ECharts 的智能家居管理前端。

## 技术栈

- Vue 3.5（组合式 API）
- Vite 5
- Pinia（状态管理）
- Vue Router 4（路由守卫）
- Element Plus（UI 组件库）
- ECharts 5（实时/历史曲线）
- Axios（HTTP）

## 目录结构

```
web/
├── index.html
├── vite.config.js          # Vite 配置 + /api 代理到 localhost:8080
├── package.json
└── src/
    ├── main.js              # 入口：Element Plus + Pinia + Router
    ├── App.vue
    ├── styles.css
    ├── api/index.js         # 后端 API 封装
    ├── utils/request.js       # Axios 实例（JWT 拦截器）
    ├── stores/auth.js         # 登录态 Pinia store
    ├── router/index.js         # 路由 + 登录守卫
    ├── layout/MainLayout.vue  # 侧边栏 + 顶栏布局
    └── views/
        ├── Login.vue          # 登录页
        ├── Dashboard.vue     # 设备总览
        ├── Realtime.vue       # 实时数据（ECharts）
        ├── History.vue        # 历史曲线（ECharts）
        ├── Control.vue        # 设备控制面板（命令下发）
        ├── Scenes.vue        # 场景联动规则
        └── Alerts.vue         # 告警日志
```

## 本地开发

```bash
npm install
npm run dev
```

默认访问 http://localhost:5173，`/api` 请求由 Vite 代理到 `http://localhost:8080`（Spring Boot）。

## 与 Spring Boot 联调

- Spring Boot 运行在 `http://localhost:8080`
- 登录默认账号由 Spring Boot 初始化：`admin / admin123`
- 命令下发链路：前端 → Spring Boot → 云 FastAPI → MQTT → 设备 → ACK 回执 → 前端展示

## 构建

```bash
npm run build
```

产物输出到 `dist/`。
