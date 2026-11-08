# Gateway SoftAP Provisioning Work Intent

## Requested Outcome

按已批准计划实现默认 `OFF` 的完整 SoftAP 配网 MVP；Task 1 已完成，当前执行
Task 2 的确定性 SoftAP 身份与 AP 启停生命周期。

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

- 从 6 字节 MAC 的后两字节生成 `IoT-Home-XXXX`。
- 校验 MAC、输出缓冲区和容量参数。
- 在 runtime 所有者内启动和停止开放 SoftAP，使用 `WIFI_MODE_APSTA`。
- 主机测试覆盖 SSID 生成、参数校验和现有生命周期状态。
- 验证默认构建与配网 `ON` 构建。

## Non-Goals

- 不修改 `gateway/main/main.c`。
- 不接入 HTTP、页面、候选 Wi-Fi/MQTT 测试或 bundle commit。
- 不烧录、不打开 COM6/COM7、不重启网关或服务器。
- 不修改 `docs/CURRENT_DEVELOPMENT_PLAN.md`。

## TDD Route

- Mode: `auto`; project explicitly requires TDD.
- Decision: `strict`.
- Reason: new runtime lifecycle behavior and build compatibility boundary.
- Verification: host RED/GREEN with `-Wall -Wextra -Werror`, then gateway
  default and provisioning `ON` builds.

## Complexity Budget

- Artifact class: medium, new runtime owner plus build switch and host test.
- Current pressure: `gateway/main/main.c` is already large.
- Projected post-change pressure: no Task 1 logic added to `main.c`.
- Planned governance: add owner component, keep `main.c` unchanged, gate the
  dependency behind the project option.

## Pre-Edit Complexity Check

- Target edit file: `iot_provisioning_runtime.c` and its test.
- Existing pressure signal: hardware logic must not accumulate in `main.c`.
- Owner fit: runtime component is the canonical hardware owner.
- Safer edit boundary: keep SSID generation and lifecycle state in the runtime
  owner; no `main.c` changes.
- Decision: `edit-in-place`.
