# Gateway SoftAP Provisioning MVP

## Goal

在网关固件中加入默认 OFF 的完整 SoftAP 配网 MVP：

- 配置缺失或损坏时启动短时 SoftAP 和本地网页；
- 校验候选 Wi-Fi/MQTT 参数；
- 在 RAM 中测试 Wi-Fi 和 MQTT；
- 测试通过后由用户显式提交；
- 使用 A/B bundle 一次保存完整配置；
- 保存成功后重启进入正常运行；
- 取消、失败、超时或异常恢复原配置。

## Architecture

新增单一运行时所有者 `iot_provisioning_runtime`，负责真实硬件动作；已有
`iot_provisioning_session`、`iot_provisioning_http`、owner、command queue、
Wi-Fi event、phase、worker 和 recovery quiesce 继续作为无硬件依赖的纯 C 策略组件。

```text
esp_http_server
  -> iot_provisioning_http
  -> iot_provisioning_runtime
       -> session / command queue / owner / phase / worker
       -> esp_wifi APSTA
       -> candidate STA test
       -> candidate MQTT test
       -> iot_product_config_save_bundle
       -> esp_restart
```

## Tech Stack

- ESP-IDF 5.5.4
- ESP32-C6
- `esp_http_server`
- `esp_wifi` APSTA
- `iot_mqtt_client`
- NVS A/B bundle
- FreeRTOS task + static queue

## Baseline / Authority Refs

```text
BaselineUsageDraft:
- Required baseline refs: AGENTS.md; docs/HANDOFF/README.md; docs/HANDOFF/_2026-11-08.md; docs/HANDOFF_2026-11-08.md
- Authority design refs: SOFTAP_PROVISIONING_API_CONTRACT.md; PROVISIONING_SESSION_DESIGN.md; PROVISIONING_HTTP_ADAPTER_DESIGN.md; PROVISIONING_WIFI_TEST_INTEGRATION_DESIGN.md; LOCAL_PROVISIONING_CREDENTIALS_DESIGN.md
- Delivered context refs: docs/aegis/baseline/2026-11-08-initial-baseline.md
- Acknowledged before plan refs: current S0/S1/S2 components and gateway main Wi-Fi/MQTT path
- Cited in plan refs: all listed above
- Missing refs: none
- Decision: continue
```

## Compatibility Boundary

- 新增 CMake 选项 `IOT_GATEWAY_PROVISIONING_ENABLE`，默认 `OFF`。
- 默认构建和现有实验室启动路径行为不变。
- 配网运行时只在实验 ON 构建中编译进主依赖。
- 测试期间不写 NVS；`/commit` 是唯一写配置入口。
- 不修改 Zigbee channel、NVRAM、RF policy 或节点协议。
- 第一版不支持 TLS、设备 PIN、captive portal 自动探测和 IPv6。

## Architecture Integrity Lens

- Invariant: 配置写入只由一次经过验证的显式提交触发。
- Canonical owner: `iot_provisioning_runtime` 拥有 HTTP server、SoftAP、候选网络和保存动作。
- Responsibility overlap: 纯策略组件不直接调用 Wi-Fi/MQTT/NVS。
- Higher-level simplification: 不为每个接口另建所有者，统一通过 runtime 串行化。
- Retirement/falsifier: 配网完成后关闭 SoftAP/HTTP 和测试 STA，恢复或重启到正常路径。
- Verdict: proceed。

## Plan-Time Complexity Check

```text
Complexity Budget:
- Artifact class: medium/high, new runtime owner + build switch + HTTP server + page
- Target files: gateway CMake/main, new gateway component, provisioning page
- Current pressure: gateway main is already 3275 lines
- Projected post-change pressure: main gains only boot decision and optional start call
- Budget result: at-risk
- Planned governance: all hardware behavior stays in new runtime component; main remains orchestrator

Plan-Time Complexity Check:
- Target files: gateway/CMakeLists.txt; gateway/main/CMakeLists.txt; gateway/main/main.c; gateway/components/iot_provisioning_runtime/*
- Existing size / shape signals: main.c already large; existing pure provisioning components are testable
- Owner fit: new runtime owns only hardware integration
- Add-in-place risk: high if Wi-Fi HTTP/AP code enters main.c
- Better file boundary: add component `iot_provisioning_runtime`
- Recommendation: add owner file
```

## Files

Create:

- `firmware/gateway/components/iot_provisioning_runtime/CMakeLists.txt`
- `firmware/gateway/components/iot_provisioning_runtime/include/iot_provisioning_runtime.h`
- `firmware/gateway/components/iot_provisioning_runtime/iot_provisioning_runtime.c`
- `firmware/gateway/components/iot_provisioning_runtime/iot_provisioning_page.html`
- `firmware/gateway/components/iot_provisioning_runtime/tests/test_iot_provisioning_runtime.c`

Modify:

- `firmware/gateway/CMakeLists.txt`
- `firmware/gateway/main/CMakeLists.txt`
- `firmware/gateway/main/main.c`
- `firmware/gateway/sdkconfig.defaults` only if an ESP-IDF option is required for HTTP server buffers
- `docs/provisioning/softap-prototype.html` only to align request fields with final runtime API

## Tasks

### Task 1: Build switch and runtime skeleton

- Files: gateway root/main CMake; runtime component CMake/header/source.
- Why: prove default OFF adds no runtime behavior and creates the canonical owner.
- Impact: default build unchanged; ON build compiles runtime.
- Verification:
  - `. C:\Espressif\v5.5.4\esp-idf\export.ps1`
  - `idf.py -C firmware/gateway -B build build`
  - `idf.py -C firmware/gateway -B build-prov -DIOT_GATEWAY_PROVISIONING_ENABLE=ON build`
- Steps:
  - [ ] Write failing host test asserting runtime start returns `ESP_ERR_INVALID_STATE` before init.
  - [ ] Compile test with `gcc -std=c11 -Wall -Wextra -Werror`; verify RED.
  - [ ] Add component skeleton with init/start/stop and CMake switch.
  - [ ] Verify test GREEN and both gateway builds pass.
  - [ ] Commit `feat: add default-off provisioning runtime scaffold`.

### Task 2: SoftAP identity and lifecycle

- Files: runtime component; host test.
- Why: device must expose stable `IoT-Home-XXXX` SSID without leaking full MAC credentials.
- Impact: AP starts only in provisioning mode.
- Verification:
  - Host test for AP SSID from 6-byte MAC: `"IoT-Home-3F9A"`.
  - ON gateway build passes with `esp_wifi` APSTA.
- Steps:
  - [ ] Add failing tests for MAC input validation and deterministic SSID.
  - [ ] Implement `iot_provisioning_make_ap_ssid()` and start/stop lifecycle.
  - [ ] Start AP with WPA2 password option disabled for MVP; never log credentials.
  - [ ] Verify host test and ON build.
  - [ ] Commit `feat: add provisioning SoftAP lifecycle`.

### Task 3: Embedded page and HTTP server

- Files: runtime source, `iot_provisioning_page.html`, test/verification script.
- Why: user needs one local page to submit credentials and see test progress.
- Impact: HTTP only binds AP interface and serves four JSON endpoints plus `/`.
- Verification:
  - Static HTML check that all four API paths exist and no simulation timer remains.
  - ON build passes with `esp_http_server`.
  - After long test, `GET /api/provision/status` returns 200 from SoftAP.
- Steps:
  - [ ] Add a host test that dispatches `/status`, `/test`, `/commit`, `/cancel` through existing `iot_http_adapter`.
  - [ ] Embed page with `EMBED_FILES`; serve `Cache-Control: no-store`.
  - [ ] Convert browser script from simulated timers to polling the real API.
  - [ ] Verify HTML/route contract and ON build.
  - [ ] Commit `feat: serve provisioning API and local page`.

### Task 4: Serialized worker and candidate Wi-Fi test

- Files: runtime component; existing owner/command/event/phase tests.
- Why: all Wi-Fi actions must be serialized and normal recovery must never race provisioning.
- Impact: normal MQTT paused; original STA config saved in RAM for rollback.
- Verification:
  - Existing host tests remain GREEN.
  - Add test that cancel clears queued command and owner generation.
  - Target code uses 20-second phase timeout.
- Steps:
  - [ ] Add failing test for stale event/generation rejection.
  - [ ] Implement static command queue task consuming START/CANCEL/WIFI_EVENT/TIMER_TICK.
  - [ ] Acquire owner, pause MQTT, copy original STA config, set APSTA and candidate STA.
  - [ ] Map disconnect reasons to session errors and restore on failure/cancel.
  - [ ] Commit `feat: add serialized provisioning Wi-Fi test`.

### Task 5: Candidate MQTT test

- Files: runtime component; host tests for URI mapping, target test.
- Why: a working Wi-Fi association alone does not prove the broker credentials are valid.
- Impact: test client uses candidate URI/credentials and is destroyed after test.
- Verification:
  - Host test confirms `mqtt://host:port` generation and TLS rejection.
  - Existing normal MQTT remains paused during test.
- Steps:
  - [ ] Add failing test for TLS request returning `IOT_PROV_ERR_TLS_NOT_CONFIGURED`.
  - [ ] Create temporary `iot_mqtt_client` with candidate config.
  - [ ] Wait bounded CONNACK, then destroy test client.
  - [ ] Restore normal MQTT on failure/cancel.
  - [ ] Commit `feat: add provisioning MQTT connectivity test`.

### Task 6: Commit A/B bundle and reboot

- Files: runtime component; product config tests.
- Why: only a fully passed test may persist credentials atomically.
- Impact: `/commit` writes one complete bundle and reboots after HTTP response.
- Verification:
  - Host test that invalid/expired `test_id` never calls commit callback.
  - Target test after long test: NVS has complete WiFi+MQTT bundle after reboot.
- Steps:
  - [ ] Register commit callback using `iot_product_config_save_bundle`.
  - [ ] Prepare immutable snapshot, save bundle, mark committed only on success.
  - [ ] Delay reboot long enough for HTTP 200 to flush.
  - [ ] On failure keep old config and keep SoftAP available.
  - [ ] Commit `feat: persist provisioning bundle after verified commit`.

### Task 7: Boot-path integration and safe fallback

- Files: `gateway/main/main.c`, root CMake, handoff docs.
- Why: production provisioning mode must start only when configuration is absent or invalid.
- Impact: default OFF remains unchanged; ON starts provisioning before normal Wi-Fi/MQTT.
- Verification:
  - OFF build has no call to runtime in map/objdump.
  - ON build passes and boot logic has one guarded branch.
- Steps:
  - [ ] Add failing compile/static test that OFF build does not reference runtime.
  - [ ] Add guarded boot decision after NVS init: valid bundle -> normal; missing/corrupt -> runtime.
  - [ ] Do not start normal WiFi/MQTT when provisioning owner is active.
  - [ ] Verify OFF/ON builds and binary size.
  - [ ] Commit `feat: gate provisioning boot path behind build option`.

### Task 8: Verification and handoff

- Files: handoff docs; plan evidence.
- Why: preserve build hashes, size, test evidence and remaining hardware work.
- Verification:
  - Run all provisioning host tests with `-Werror`, `-fanalyzer`, and `-DNDEBUG`.
  - Build gateway OFF and ON.
  - Record binary sizes and hashes.
  - Confirm COM6/COM7 unaffected and no flash performed.
- Steps:
  - [x] Run host-test matrix.
  - [x] Build gateway default and provisioning variants.
  - [x] Record status/hash/size in daily handoff.
  - [x] Explicitly add only related files and commit.
  - [x] Schedule hardware tests after 8h soak finishes.

Hardware acceptance runbook:
`docs/aegis/work/2026-11-08-gateway-softap-provisioning/30-hardware-acceptance.md`.
It is not executed until the user explicitly authorizes a hardware window.

## Verification Commands

```powershell
. C:\Espressif\v5.5.4\esp-idf\export.ps1
idf.py -C firmware/gateway -B build build
idf.py -C firmware/gateway -B build-prov -DIOT_GATEWAY_PROVISIONING_ENABLE=ON build
```

```powershell
gcc -std=c11 -Wall -Wextra -Werror -Ifirmware/common/iot_provisioning_session/include `
  firmware/common/iot_provisioning_session/iot_provisioning_session.c `
  firmware/common/iot_provisioning_session/tests/test_iot_provisioning_session.c `
  -o build/test_provisioning_session.exe
.\build\test_provisioning_session.exe
```

## Risks and Rollback

- Risk: adding HTTP server and page could overflow app partition.
  - Rollback: keep option OFF; remove embedded page if ON build exceeds budget.
- Risk: APSTA switch could race normal recovery.
  - Rollback: owner gate and recovery quiesce remain mandatory; runtime does not start otherwise.
- Risk: commit could leave partial configuration.
  - Rollback: only `iot_product_config_save_bundle` is allowed; legacy two-key save is forbidden.
- Risk: hardware cannot be tested while COM6 is in long soak.
  - Rollback: compile-only verification now; no flash or port open until soak completes.

## Retirement

- SoftAP/HTTP server and candidate STA must stop after commit/cancel/failure.
- Temporary MQTT client and credential copies must be destroyed/zeroed.
- No duplicate provisioning owner may be added to `main.c`.
- Legacy provisioning fallback remains for default OFF build only.
