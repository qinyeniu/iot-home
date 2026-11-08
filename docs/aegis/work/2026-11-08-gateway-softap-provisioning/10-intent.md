# Gateway SoftAP Provisioning Work Intent

## Requested Outcome

按已批准计划实现默认 `OFF` 的完整 SoftAP 配网 MVP；Task 1、Task 2 和 Task 3
已完成，下一步执行 Task 4 的串行 worker 与候选 Wi-Fi 测试。

## Parent Plan

- `docs/aegis/plans/2026-11-08-gateway-softap-provisioning.md`

## Baseline Read Set

- `AGENTS.md`
- `docs/HANDOFF/README.md`
- `docs/HANDOFF/_2026-11-08.md`
- `docs/HANDOFF_2026-11-08.md`
- `docs/aegis/baseline/2026-11-08-initial-baseline.md`
- `docs/aegis/plans/2026-11-08-gateway-softap-provisioning.md`

## Scope

- 新增内嵌配网页面，表单字段与最终 API 契约一致。
- 新增 `/`、`/api/provision/status`、`/test`、`/commit`、`/cancel` 路由。
- HTTP 响应统一设置 `Cache-Control: no-store`。
- HTTP socket 仅绑定 SoftAP netif。
- 页面使用真实 fetch 轮询，不保留模拟测试/保存定时器。
- 主机检查页面契约，并通过现有 HTTP adapter 验证四个 API 路由。
- 验证默认构建与配网 `ON` 构建。

## Non-Goals

- 不修改 `gateway/main/main.c`。
- 不接入候选 Wi-Fi/MQTT 测试或 bundle commit。
- 不烧录、不打开 COM6/COM7、不重启网关或服务器。
- 不修改 `docs/CURRENT_DEVELOPMENT_PLAN.md`。

## TDD Route

- Mode: `auto`; project explicitly requires TDD.
- Decision: `strict`.
- Reason: new runtime lifecycle behavior and build compatibility boundary.
- Verification: host RED/GREEN with `-Wall -Wextra -Werror`, then gateway
  default and provisioning `ON` builds.

## Complexity Budget

- Artifact class: medium/high, embedded page plus HTTP server integration.
- Current pressure: runtime source is about 220 lines and already owns Wi-Fi.
- Projected post-change pressure: HTTP routing and socket binding added.
- Planned governance: put HTTP server code in an internal runtime submodule;
  keep `main.c` unchanged.

## Pre-Edit Complexity Check

- Target edit file: new internal HTTP server module plus runtime lifecycle call.
- Existing pressure signal: WiFi lifecycle and HTTP request handling are
  separate concerns but share one runtime owner.
- Owner fit: internal server module remains inside `iot_provisioning_runtime`.
- Safer edit boundary: add an internal module instead of growing `main.c`.
- Decision: `add owner file`.
