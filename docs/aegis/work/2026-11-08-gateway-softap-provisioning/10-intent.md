# Gateway SoftAP Provisioning Work Intent

## Requested Outcome

按已批准计划实现默认 `OFF` 的完整 SoftAP 配网 MVP；当前只执行 Task 1
运行时骨架、CMake 默认 `OFF/ON` 开关和主机测试。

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

- 新增 `iot_provisioning_runtime` 组件骨架。
- 新增默认 `OFF` 的 `IOT_GATEWAY_PROVISIONING_ENABLE`。
- 主机测试覆盖未初始化时启动返回 `ESP_ERR_INVALID_STATE`。
- 验证默认构建与配网 `ON` 构建。

## Non-Goals

- 不修改 `gateway/main/main.c`。
- 不接入 SoftAP、HTTP、页面、Wi-Fi/MQTT 测试或 bundle commit。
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

- Target edit file: new `iot_provisioning_runtime.c`.
- Existing pressure signal: hardware logic must not accumulate in `main.c`.
- Owner fit: runtime component is the canonical hardware owner.
- Safer edit boundary: add owner file.
- Decision: `add owner file`.
