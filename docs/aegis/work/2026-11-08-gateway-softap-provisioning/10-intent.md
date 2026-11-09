# Gateway SoftAP Provisioning Work Intent

## Requested Outcome

按已批准计划实现默认 `OFF` 的完整 SoftAP 配网 MVP；Task 1 至 Task 8 已完成，
包括运行时、A/B commit、启动门控、主机矩阵和 OFF/ON 构建验证。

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

- 新增串行 provisioning worker 和静态深度 2 命令队列。
- `/test` 进入 queued，worker 独占处理 START/CANCEL/WIFI_EVENT/TIMER_TICK。
- 使用 20 秒阶段超时、Wi-Fi event adapter 和 owner generation 拒绝旧事件。
- 在 APSTA 下保存原 STA 配置、安装候选 STA 配置并连接。
- 失败或取消时断开候选网络、恢复原 STA 并释放 provision owner。
- 主机测试覆盖旧 generation/test_id 命令拒绝。
- 验证默认构建与配网 `ON` 构建。
- 记录 Task 8 的主机矩阵、页面契约、二进制大小、SHA256 和 MAP 边界。

## Non-Goals

- 不修改 `gateway/main/main.c`。
- 不接入 MQTT 候选测试或 bundle commit。
- 不烧录、不打开 COM6/COM7、不重启网关或服务器。
- 不修改 `docs/CURRENT_DEVELOPMENT_PLAN.md`。

## TDD Route

- Mode: `auto`; project explicitly requires TDD.
- Decision: `strict`.
- Reason: new runtime lifecycle behavior and build compatibility boundary.
- Verification: host RED/GREEN with `-Wall -Wextra -Werror`, then gateway
  default and provisioning `ON` builds.

## Complexity Budget

- Artifact class: high, FreeRTOS worker, Wi-Fi events, command serialization and
  session handoff.
- Current pressure: runtime already owns AP, HTTP server and lifecycle.
- Projected post-change pressure: candidate STA transitions and rollback added.
- Planned governance: split request handling, worker execution, and pure
  command-policy checks into modules; keep `main.c` unchanged.

## Pre-Edit Complexity Check

- Target edit file: runtime worker, HTTP adapter callback, and session Wi-Fi
  snapshot accessor.
- Existing pressure signal: asynchronous Wi-Fi events can race HTTP and timer.
- Owner fit: runtime remains the sole hardware owner; worker is its internal
  executor.
- Safer edit boundary: add an internal worker module and pure policy helper.
- Decision: `add owner file`.
