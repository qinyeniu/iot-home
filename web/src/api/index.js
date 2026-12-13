import http from '../utils/request'

// 认证
export const login = (data) => http.post('/auth/login', data)
export const getProfile = () => http.get('/auth/profile')

// 设备
export const listDevices = (params) => http.get('/devices', { params })
export const getDevice = (id) => http.get(`/devices/${id}`)
export const sendCommand = (id, data) => http.post(`/devices/${id}/commands`, data)

// 遥测（历史数据）
export const getTelemetry = (id, params) => http.get(`/devices/${id}/telemetry`, { params })

// 场景规则
export const listScenes = (params) => http.get('/scenes', { params })
export const createScene = (data) => http.post('/scenes', data)
export const updateScene = (id, data) => http.put(`/scenes/${id}`, data)
export const deleteScene = (id) => http.delete(`/scenes/${id}`)

// 告警日志
export const listAlerts = (params) => http.get('/alerts', { params })
export const ackAlert = (id) => http.put(`/alerts/${id}/ack`)
// 规则引擎（云 /api/rules，经 SpringBoot 代理）
export const listRules = (params) => http.get('/rules', { params })
export const createRule = (data) => http.post('/rules', data)
export const updateRule = (id, data) => http.put(`/rules/${id}`, data)
export const deleteRule = (id) => http.delete(`/rules/${id}`)
export const enableRule = (id) => http.post(`/rules/${id}/enable`)
export const disableRule = (id) => http.post(`/rules/${id}/disable`)
// 规则执行审计（云 /api/rule-executions，经 SpringBoot 代理，只读）
export const listRuleExecutions = (params) => http.get('/rule-executions', { params })

