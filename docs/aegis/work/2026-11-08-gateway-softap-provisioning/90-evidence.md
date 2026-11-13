# Gateway SoftAP Provisioning Evidence

## Task 1

- RED: the target host build failed because
  `iot_provisioning_runtime.c` and `iot_provisioning_runtime.h` did not exist.
- GREEN: `test_iot_provisioning_runtime.c` passed with
  `gcc -std=c11 -Wall -Wextra -Werror`.
- Regression: provisioning host tests passed 9/9 (`session`, `command`,
  `wifi_owner`, `wifi_event`, `wifi_phase`, `worker`, `recovery_quiesce`,
  `http`, `runtime`).
- OFF build: passed with ESP-IDF 5.5.4;
  `build/compile_commands.json` does not contain
  `iot_provisioning_runtime`.
- ON build: passed with
  `-DIOT_GATEWAY_PROVISIONING_ENABLE=ON`;
  `build-prov/compile_commands.json` contains
  `iot_provisioning_runtime`, and the build log lists
  `iot_provisioning_runtime.c.obj` plus `libiot_provisioning_runtime.a`.
- OFF binary: 1,462,720 B, SHA256
  `C93AC91080DB154D1EB0A59888DFB09C10E058BB61A72FC0C4B3AA19BB9F9626`.
- ON binary: 1,462,720 B, SHA256
  `EC967C5DCE616A09A9DAEF1BB53931D274ACADB92794F487222B356B157EF810`.
- Hardware safety: no flash, no COM6/COM7 access, no gateway or server reboot.

## Task 2

- RED: the host test failed to compile because
  `iot_provisioning_runtime_make_ap_ssid` did not exist.
- GREEN: `24:0A:C4:11:3F:9A` produces `IoT-Home-3F9A`; null MAC, null output,
  and short output buffers return `ESP_ERR_INVALID_ARG`.
- Regression: provisioning host tests passed 9/9.
- Analyzer: the runtime host test passed with `-DNDEBUG -fanalyzer`.
- OFF build: passed; runtime remains absent from `build/compile_commands.json`.
- ON build: passed; runtime is present and
  `riscv32-esp-elf-nm -u` shows the expected Wi-Fi, netif, and event-loop
  references.
- OFF binary: 1,462,720 B, SHA256
  `8A12D494080E791BB6CE0BB23D8432DEC45DFB91634B7EF1729FF6CD59354FBC`.
- ON binary: 1,462,720 B, SHA256
  `5868D2DC3F958ACCDCD152F35AAA728A93DED66F8D2A1714BC99B56946877A01`.
- Hardware safety: no flash, no COM6/COM7 access, no gateway or server reboot.

## Task 3

- Host tests: provisioning suite passed 10/10, including the new four-route
  contract test.
- Page contract: all four API paths, all request fields, real `fetch`, no
  simulation markers, no external UI assets, and Node JavaScript syntax passed.
- Browser: Playwright desktop test flow (`/test` -> `test_passed` -> `/commit`)
  and mobile layout passed with no console or page errors.
- Screenshots: `tools/tests/provisioning_page_desktop_20261108.png` and
  `tools/tests/provisioning_page_mobile_20261108.png` (local evidence only).
- ON build: passed with `EMBED_FILES` and the HTTP server module.
- `riscv32-esp-elf-nm -u` confirms HTTP server, AP netif binding, and embedded
  page symbol references.
- OFF build: passed; runtime remains absent from `build/compile_commands.json`.
- OFF binary: 1,462,720 B, SHA256
  `1261749164008BD73C4E851C05E0C18995D5D57D21D71CC3CF24B2F5B3CEF330`.
- ON binary: 1,462,720 B, SHA256
  `24A86FBBA81239E539B659B29213E0296E00F9DA6F2A86AF93097B8753719B28`.
- Hardware safety: no flash, no COM6/COM7 access, no gateway or server reboot.

## Task 4

- RED/GREEN: queued-state handling, queue-full cancellation, Wi-Fi config
  snapshot access, Wi-Fi event error preservation, and post-release stale
  event/timer rejection were added and verified.
- Host tests: provisioning matrix passed 11/11.
- Analyzer: session, HTTP adapter, and runtime worker policy passed
  `-DNDEBUG -fanalyzer`.
- Page/browser: page contract, Node syntax, and Playwright desktop/mobile flows
  passed with the `queued` response contract.
- ON build: passed with the static queue, serialized worker, Wi-Fi event
  handlers, 20-second phase timeout, and candidate STA lifecycle.
- `riscv32-esp-elf-nm -u` confirms `xQueueGenericCreateStatic`,
  `xTaskCreatePinnedToCore`, Wi-Fi connect/config/disconnect, timer, and event
  registration references.
- OFF build: passed; runtime remains absent from `build/compile_commands.json`.
- OFF binary: 1,462,720 B, SHA256
  `07B8AA573A83A6E465DA691DC9E35D36F9D67971A222A1A3F54EE48BFA0F9108`.
- ON binary: 1,462,720 B, SHA256
  `136AFB38B87684ED341920320F5EA20336AA700A5F78BA8C1B2F3D16309AEE1C`.
- Hardware safety: no flash, no COM6/COM7 access, no gateway or server reboot.
- Boundary: runtime currently starts before any normal MQTT client; Task 7 must
  preserve that ordering or add explicit MQTT pause/resume hooks.

## Task 5

- RED/GREEN: MQTT config snapshot access and MQTT event command generation,
  validation, stale rejection, and worker policy handling were added.
- Host tests: provisioning matrix passed 11/11.
- Analyzer: session, command, and worker policy passed
  `-DNDEBUG -fanalyzer`.
- Contract: plain `mqtt://` only; TLS remains `TLS_NOT_CONFIGURED` and is
  rejected before queueing.
- ON build: passed with temporary MQTT client, 20-second CONNACK timeout,
  connected/disconnect serialization, success teardown, and failure rollback.
- `riscv32-esp-elf-nm -u` confirms `iot_mqtt_client_create`,
  `iot_mqtt_client_start`, and `iot_mqtt_client_destroy` references.
- OFF build: passed; runtime remains absent from `build/compile_commands.json`.
- OFF binary: 1,462,720 B, SHA256
  `A0C741FEA0D2A34D80DD439691E54075D9A8056020D0B7F8014A2A2096708FCD`.
- ON binary: 1,462,720 B, SHA256
  `568FE0422554662B361BB33991D0736AB79DDB9DDF83BA0F38666B4D02F17AFB`.
- Hardware safety: no flash, no COM6/COM7 access, no gateway or server reboot.
- Boundary: no real router/broker end-to-end test; normal MQTT remains absent
  until Task 7 boot gating.

## Task 6

- RED/GREEN: bundle-to-product-config mapping and invalid/expired commit callback
  exclusion were added and verified.
- Host tests: provisioning matrix passed 12/12.
- Analyzer: HTTP adapter and commit mapping passed `-DNDEBUG -fanalyzer`.
- Commit only writes through `iot_product_config_save_bundle`; save failure
  returns an error, leaves the old bundle active, and does not reboot.
- Success schedules a one-shot `esp_restart` after 2 seconds so the HTTP 200 can
  flush.
- ON build: passed with `iot_provisioning_runtime_commit.c`, mapping, A/B save,
  and reboot timer.
- `riscv32-esp-elf-nm -u` confirms `iot_product_config_save_bundle`,
  `esp_timer_start_once`, `esp_timer_create`, and `esp_restart`.
- OFF build: passed; runtime remains absent from `build/compile_commands.json`.
- OFF binary: 1,462,720 B, SHA256
  `CDC4114DBDC452D01DFD2129C129B8093482DBC716A68DACAABCCE7D92E9EFB3`.
- ON binary: 1,462,720 B, SHA256
  `F4CABE1D7319652E70B6C63205B8275D10A186DC8680D32BC738667F32B7B98B`.
- Hardware safety: no flash, no COM6/COM7 access, no gateway or server reboot.
- Boundary: A/B NVS write and post-commit reboot were compile/host verified only;
  hardware verification remains blocked by the soak window.

## Task 7

- RED/GREEN: the static boot-gate test initially failed for a missing guarded
  `main.c` branch, then passed after integration.
- Boot decision: valid A/B bundle -> normal startup; missing/corrupt bundle ->
  provisioning runtime; runtime start failure -> normal lab fallback.
- Provisioning success returns from `app_main` before normal Wi-Fi, MQTT, Zigbee,
  OLED, and local control initialization.
- OFF-only static check: `build/compile_commands.json` contains no runtime and
  the OFF MAP runtime reference count is 0.
- ON-only static check: `build-prov/compile_commands.json` contains runtime and
  the ON MAP runtime reference count is 1310.
- Host tests: provisioning matrix passed 12/12; page contract passed.
- OFF binary: 1,462,720 B, SHA256
  `F932A230A86085A54D9BF3710B57D81B9D900E29C0BF24DBE63B1DF05440A8E5`.
- ON binary: 1,543,808 B, SHA256
  `03A6C6E89A1D3ABA79DF8B1421D207112387E03EDDF5F53C54F5A48DCBC7B950`.
- Size delta: ON is 81,088 B larger; app partition remains 58% free.
- Hardware safety: no flash, no COM6/COM7 access, no gateway or server reboot.
- Boundary: fallback and real provisioning boot behavior were not hardware-tested.

## Task 8

- Host runner: `firmware/gateway/tests/run_provisioning_host_tests.ps1`.
- Flags: `-std=c11 -Wall -Wextra -Werror -fanalyzer -DNDEBUG`.
- Host matrix: passed 12/12 (`session`, `command`, `wifi_owner`, `wifi_event`,
  `wifi_phase`, `worker`, `recovery_quiesce`, `http`, `routes`, `runtime`,
  `worker_policy`, `commit_map`).
- Page contract: `verify_provisioning_page.ps1` passed.
- Boot gate contract: `verify_provisioning_boot_gate.ps1` passed.
- Final OFF build: passed; `build/iot-home-gateway.bin` is 1,462,720 B,
  SHA256 `9924AB2DE8E86407E41078A127440FE8E03266D1AD63DC3FC4F545C3907A9BE4`.
- Final ON build: passed; `build-prov/iot-home-gateway.bin` is 1,543,808 B,
  SHA256 `9242F7A3946075BF0A76AEFEFC13C5583F8729B0D686AAFB0E8724F352F52AE9`.
- Size delta: ON is 81,088 B larger; the app partition remains 58% free.
- Runtime boundary: OFF MAP reference count is 0; ON MAP reference count is
  1310. OFF compile commands contain no runtime; ON compile commands include it.
- Soak state: PID `35396` is no longer present; the COM6/COM7 logs last updated
  at `2026-11-08 17:44`. No serial port was opened in this round.
- Hardware safety: no flash, no COM6/COM7 access, no gateway or server reboot.
- Complexity: `iot_provisioning_runtime_worker.c` is 894 lines, above the
  800-line pressure line; behavior was not changed in Task 8. Plan a later
  Wi-Fi/MQTT worker split before adding more runtime behavior.
- Hardware acceptance runbook:
  `docs/aegis/work/2026-11-08-gateway-softap-provisioning/30-hardware-acceptance.md`.
  It was initially scheduled here; execution began in the 2026-11-10 section
  below.

## Hardware Bring-Up: 2026-11-10

- RED: the extended boot-gate contract failed because
  `sdkconfig.defaults` did not contain `CONFIG_LWIP_DHCPS=y`.
- GREEN: after enabling the DHCP server, the contract passed and the ON
  `sdkconfig.h` contained `#define CONFIG_LWIP_DHCPS 1`.
- Host matrix: 12/12 passed after the configuration change.
- Final OFF build: 1,468,400 B, SHA256
  `7E6BBA591B8B29D4927745E7B45734F9E3649F9728F10CAA0F9FBD69EA4EF28F`.
- Final ON build: 1,549,488 B, SHA256
  `8770D3DA91F2D51E3D382F5F6AB0521C2737A676DB9873CADD0753FABB105D4C`.
- Flash: COM6 `app-flash` only, starting at `0x00010000`; data hash verified.
  No bootloader, partition table, NVS, or Zigbee data write was requested.
- First boot after the fix: no acceptable A/B bundle, DHCP server started on
  `WIFI_AP_DEF` at `192.168.4.1`, and normal gateway startup was deferred.
- SSID scan: `IoT-Home-90DD`, open authentication, 2.4 GHz, BSSID
  `98:88:e0:70:90:dd`.
- H1 passed at the serial/boot level. H2-H7 were not executed.
- Host WLAN incident: temporary profiles were added and profile connection
  modes changed in an attempt to test the SoftAP from the agent host. No WiFi
  or MQTT password was read or modified. The temporary profiles were deleted,
  connection modes restored, and `CU_0D84_5G` reconnected.
- Policy correction: the agent must not switch or disconnect the host WLAN.
  Wireless-side provisioning tests must be performed by the user unless a
  later instruction explicitly authorizes that specific action.
- User-side smoke helper: `tools/tests/provisioning_client_smoke.ps1`.
- Static safety contract: `firmware/gateway/tests/verify_provisioning_client_smoke_contract.ps1`.
  It forbids WLAN connect/disconnect/profile mutation and file writes.
- Helper validation: `-ValidateOnly` passed; with the host on `CU_0D84_5G`, the
  SSID guard refused to issue HTTP requests. No WLAN state changed.

## H7 Static Guard: 2026-11-10

- Added `firmware/gateway/tests/verify_provisioning_secret_logging.ps1`.
- The contract scans production `.c` and `.h` files in the provisioning
  components plus `iot_product_config`, excluding test directories.
- It rejects direct `ESP_LOG*`, `printf`, `fprintf`, `fputs`, `puts`, and
  `syslog` calls so future changes cannot add unfiltered credential output.
- Wired the contract into `run_provisioning_host_tests.ps1`; the host matrix now
  passes 17/17 with `secret_logging`, `acceptance_script`, `http_fallbacks`, and
  `post_commit_script`.
- Page, boot-gate, and client-smoke contracts also passed.
- No COM6/COM7 port was opened; no flash, reboot, host WLAN change, or secret
  file access occurred.
- Boundary: this is a source-level guard. H7 hardware log and HTTP response
  inspection still requires the user-operated wireless session.

## Worker Maintainability Split: 2026-11-10

- Moved credential clearing, Wi-Fi/MQTT failure recording, and STA config
  save/restore from `iot_provisioning_runtime_worker.c` into
  `iot_provisioning_runtime_worker_support.c`.
- `iot_provisioning_runtime_worker.c`: 894 lines before, 800 lines after.
- `iot_provisioning_runtime_worker_support.c`: 133 lines.
- Added the support source to the component CMake sources.
- Host matrix: 17/17 passed, including `worker_support`, `secret_logging`,
  `acceptance_script`, `http_fallbacks`, and `post_commit_script`.
- Added `test_iot_provisioning_worker_support.c` plus minimal ESP timer/Wi-Fi/
  netif headers. It covers ms conversion, full secret-buffer clearing,
  Wi-Fi/MQTT failure-field mapping, and STA save/restore success/failure paths.
- Page, boot-gate, and client-smoke contracts passed.
- Default OFF build passed: 1,468,400 B, SHA256
  `C6F026695C4175FC60454A74FB207656811555D7D40671181423B134EA3B0B40`.
- Provisioning ON build passed: 1,549,504 B, SHA256
  `ACB84E856184B94757EE86F3FB70CDE4029B81C36D0D4FF0C3FF2B1D7AC9836A`.
- The support source appears in ON `compile_commands.json` and is absent from
  OFF. ON grew by 16 B; the app partition still has 58% free.
- No COM6/COM7 port was opened; no flash, reboot, host WLAN change, or secret
  file access occurred.
- Boundary: COM6 still runs the earlier ON image with SHA256
  `8770D3DA91F2D51E3D382F5F6AB0521C2737A676DB9873CADD0753FABB105D4C`.

## Provisioning Page Browser Regression: 2026-11-10

- Served the embedded page locally on `127.0.0.1:8137`; the temporary server
  was stopped after the run.
- `provisioning_page_playwright.py` passed the desktop and mobile flows with
  mocked status, test, commit, and cancel APIs.
- The flow exercised test connection, commit enablement, save, and responsive
  mobile layout at 1280x900 and 390x844.
- No console errors, page errors, or secret-field assertions failed.
- Screenshots were refreshed under `tools/tests/`; they remain local evidence
  and were not added to this commit.
- No COM6/COM7 port was opened; no flash, reboot, host WLAN change, or real
  credential access occurred.

## User-Side Acceptance Script: 2026-11-10

- Added `tools/tests/provisioning_acceptance.ps1` with phased `ReadOnly`,
  `Failure`, `SuccessNoCommit`, `Commit`, and `VerifyProvisioning` modes.
- The script requires PowerShell 7, refuses to issue HTTP requests unless the
  current SSID starts with `IoT-Home-`, and never changes WLAN state.
- Wi-Fi/MQTT passwords are prompted with `Read-Host -AsSecureString`, removed
  from use after the request, and checked against the completed log.
- Logs contain timestamps, endpoint names, HTTP status, state, test IDs, and
  non-secret error codes only. They are written to `tools/tests/logs/`.
- `ValidateOnly` passed, the static WLAN/file-safety contract passed, and a
  guarded `ReadOnly` run correctly refused to issue HTTP while the host was not
  connected to `IoT-Home-*`.
- `CompleteFlow` added for one-pass H4, manual reboot, non-persistence check,
  and H5 using the same in-memory credentials; no secret is logged.

## Hardware Wireless Acceptance: 2026-11-10

- H2 PASS: `IoT-Home-90DD`, page HTTP 200, `Cache-Control: no-store`, status
  HTTP 200, state `waiting`, `can_commit=False`.
- H3 failure/timeout PASS: test ID `tmp-221d48829aea8199` reached
  `test_failed` with `WIFI_ASSOC_TIMEOUT:wifi_ssid`; commit stayed disabled.
- H3 cancel PASS: test ID `tmp-00e52c32fe6c0bad` returned 202, cancel returned
  200, and state returned to `waiting/idle/idle/idle`.
- H3 reboot persistence PASS twice: after restart the device still served the
  provisioning AP and reported `waiting` with commit disabled.
- A second failure/cancel pass produced the same result with test IDs
  `tmp-5ba27c977c9fe90c` and `tmp-04d201c4570b26c4`.
- H4 did not reach HTTP: local validation rejected the entered WPA2 password
  because it was outside 8-63 UTF-8 bytes.
- H5 did not reach HTTP: MQTT TLS was selected, but this MVP only supports
  plain MQTT (`mqtt_tls=false`).
- Follow-up UX hardening: WPA2 input retries up to three times, and TLS `Y`
  produces a warning plus a new prompt instead of aborting the whole phase.
- Secret scan: no password values appear in the logs; only the generic
  password-length validation message matched the word `password`.
- No persistent commit occurred. COM6 remains in provisioning mode with no
  usable A/B bundle.

## Provisioning HTTP Error Fallback: 2026-11-10

- `api_handler` body-read, lock, and dispatch failures now return JSON with
  `Cache-Control: no-store` instead of `httpd_resp_send_err` HTML.
- Added `verify_provisioning_http_fallbacks.ps1` to the host matrix; it rejects
  any future `httpd_resp_send_err` use in the provisioning HTTP adapter.
- Host matrix: 17/17 passed.
- Default OFF build: 1,468,400 B, SHA256
  `1B2515F46E351BF7D539D8DDB9EBA3E8087520DE053957F38B65AE8B26C7C177`.
- Provisioning ON build: 1,549,584 B, SHA256
  `A41EB80EA3A5DCF7678E5879B4DB60D63EB7A38ADB500FA0C9B0F2C77EEBA7A2`;
  the app partition has 58% free.
- The new ON artifact was not flashed. COM6 still runs the earlier ON image
  used for the H2/H3 hardware results.
- At 22:24 the first `CompleteFlow` run timed out on the initial status GET
  after 8 seconds, before credential entry. Added bounded retries for read-only
  page/status requests; POST test/cancel/commit requests are not retried.

## Post-Commit H6/H7 Script: 2026-11-10

- Added `tools/tests/provisioning_post_commit_check.ps1` for use after a
  successful H5 commit and a return to normal Wi-Fi.
- It scans visible SSIDs for the absence of `IoT-Home-*`, captures two 90-second
  COM6 boots, and requires A/B bundle, Wi-Fi, and `Gateway ready` markers.
- It rejects provisioning-mode markers and scans every `.log` for
  `wifi_password`/`mqtt_password` fields.
- A `-SkipSerial` run at 22:59 found host SSID `CU_0D84_5G`, five visible
  networks, no provisioning AP, and no credential fields. This is not H6 pass
  because no serial boot was captured.
- At 23:06 the full run failed before capture because COM6 was not enumerated;
  only COM1, COM2, COM8, and COM9 were present. The device connection must be
  restored before H6 can continue.

## Cross-Day Hardware Recheck: 2026-11-11

- Port enumeration now includes COM6 and COM7.
- COM6 parent MAC is `98:88:E0:71:32:CC`; passive capture reports
  `Project name: iot-home-gateway`, so COM6 is the gateway.
- COM7 parent MAC is `98:88:E0:70:90:DC`; passive capture reports
  `Project name: iot-home-switch-node`, so COM7 is node B.
- COM6 boot log reports `No usable A/B product bundle`, DHCP
  `192.168.4.1`, `Provisioning mode active`, and `Returned from app_main()`.
- The post-commit helper now uses `capture_serial_no_reset.py`; reset-style
  capture was discarded as unreliable because it missed boot output.
- An empty serial log is now a hard failure, and `-SkipSerial` returns
  `RESULT INCOMPLETE` with exit code 2 instead of a false PASS.
- A 30-second COM6 capture correctly failed H6 because the gateway entered
  provisioning. H4/H5 are still not committed and must be run by the user after
  connecting to `IoT-Home-90DD`.

## 2026-11-12 Recheck

- Passive COM6 capture again reports `Project name: iot-home-gateway`.
- The boot log contains `No usable A/B product bundle`, DHCP on
  `192.168.4.1`, `Provisioning mode active`, and `Returned from app_main()`.
- Host WLAN remains `CU_0D84_5G`; no WLAN state was changed by the agent.
- H4/H5 remain pending, and H6/H7 cannot pass until a real commit succeeds.

## One-Shot Wi-Fi-Switch Runner: 2026-11-12

- Added `tools/tests/run_provisioning_after_wifi_switch.ps1` plus a `.cmd`
  entry point for users who have already connected to `IoT-Home-90DD`.
- The runner executes H4/H5, waits for the post-H4 reboot to return a fresh
  `waiting/can_commit=false` state, then waits for the user's manual switch
  back to normal Wi-Fi before running H6/H7.
- The runner presets non-secret MQTT fields from the current deployment and
  prompts only for the MQTT password.
- Preflight verifies `COM6` and Python `pyserial` before credential entry;
  plain MQTT is selected without an extra TLS prompt.
- Post-commit verification now waits up to 60 seconds for the provisioning AP
  to disappear instead of failing on one stale scan.
- At 09:22 the host briefly saw `IoT-Home-90DD`, which disappeared about
  59 seconds later and remained absent at 09:25. H4/H5 had not run, so this is
  not commit evidence. No COM port was opened.
- First real runner attempt at 21:24:18 connected to `IoT-Home-90DD` and passed
  COM6/pyserial preflight, but `/api/provision/status` timed out five times.
  Windows WLAN events show repeated association/security transitions, and
  DHCP never issued a `192.168.4.x` lease.
- A 20-second passive COM6 capture at 21:28 showed a normal provisioning boot
  with `DHCP server started ... 192.168.4.1`; no second reset occurred during
  the capture. This failure is before credential submission, not a Wi-Fi or
  MQTT configuration rejection.
- The runner now gates on SSID, host IPv4, and stable status API readiness for
  up to 180 seconds before entering H4/H5.
- AP visibility was intermittent: visible at 21:36, then absent for all 20
  scans from 21:40:05 through 21:41:04.
- A reconnect-resilience candidate increases SoftAP `max_connection` from 1
  to 4 so rapid Windows/DHCP reconnects do not contend for one stale slot.
- The final ON image is 1,549,600 B with SHA256
  `439F9D4F68B828FB96F411EED3007F8A1E43B0872FB2635E818B9581E7E800AC`.
  It retains the default 802.11n AP protocol and changes only
  `max_connection` to 4.
- Default OFF regression also built successfully at 1,468,400 B with SHA256
  `1348ED05506E24F5AB298BA94306372E1E8A3430C9249D76FEF0496512865219`.
- Two later attempts at 21:51 and 21:52 passed the portal gate with
  `192.168.4.2` and HTTP 200, then failed with `句柄无效` while reading a
  secure password. No test request was submitted.
- The runner now invokes child PowerShell without piping its output, preserving
  the console input handle. A standalone PTY check confirmed SecureString
  reading works; host tests still pass 18/18.
- At 23:09 the AP lease reached `192.168.4.2`, but the status API alternated
  between ready and error. Windows returned to `CU_0D84_5G` at 23:11:04.
- A second attempt at 23:11:41 got the lease immediately, then the driver
  disconnected `IoT-Home-90DD` one second later and Windows auto-connected to
  `CU_0D84_5G`.
- WLAN operational events show security/association start-stop pairs every
  1-3 seconds throughout 23:09-23:11. This is link-layer instability, not a
  provisioning HTTP failure.
- The final 4-slot ON image was flashed only to app offset `0x10000`; esptool
  reported a verified data hash. Boot reports app version `9612f56-dirty`,
  compile time `Nov 12 2026 23:31:17`, no A/B bundle, DHCP `192.168.4.1`, and
  provisioning active.
- After flashing, a forced WLAN scan (`WlanScan`) found `IoT-Home-90DD` with
  BSSID `98:88:e0:70:90:dd`, 2.4 GHz channel 1, and 86% signal. `netsh` alone
  can return a stale list, so forced scanning is required for visibility proof.
- The WLAN boundary remains read-only: no connect, disconnect, profile add,
  profile delete, or auto-connect change exists in the runner.
- Results and child-log paths are written to
  `tools/tests/logs/provisioning-wifi-switch-result-*.json`.
- Verification without hardware: PowerShell parse checks passed, dependency
  `ValidateOnly` checks passed, the new contract passed, and the host matrix
  reached 18/18 PASS. A normal-Wi-Fi run was rejected with exit code 1.
- First post-flash run on 2026-11-13 started at 00:20:43. The portal was
  ready at 00:20:52 with `192.168.4.2`, but Windows WLAN events show the
  AX211 driver disconnected `IoT-Home-90DD` at 00:21:10 and Windows then
  associated with `CU_0D84_5G`. The acceptance process timed out after nine
  status retries and wrote FAIL at 00:24:54. No test, candidate, or commit
  request was sent, so H4 did not start and no credentials were applied.
- A second run started at 08:05:59 on 2026-11-13 and passed the portal gate.
  The H4 test was accepted with HTTP 202 at 08:06:28. It reached
  `test_failed` with step state `passed/failed/pending` and error
  `WIFI_ASSOC_TIMEOUT:wifi_ssid`. The host step passed, but the gateway
  failed to associate to the candidate Wi-Fi within the 20-second timeout.
  MQTT was not reached, and no candidate or commit request was sent.
- From 08:06:55 the AX211 repeatedly rebuilt its association with the
  provisioning AP. At 08:07:41 the driver disconnected `IoT-Home-90DD` and
  Windows returned to `CU_0D84_5G`. Status polling then exhausted retries,
  and the runner wrote FAIL at 08:08:28. Because ESP32-C6 supports only
  2.4 GHz, the candidate SSID must not be a 5 GHz SSID such as `CU_0D84_5G`.
- NCSI and NetworkProfile logs do not support a no-Internet disconnect
  theory: NetworkProfile still recorded an Internet connection profile at
  08:06:10, and NCSI did not report a capability reset until 08:07:41, after
  19 provisioning-AP security start/stop cycles and the driver-level link
  loss. Windows returned to the known `CU_0D84_5G` profile only after the
  provisioning AP link was lost.
- A third run started at 08:16:55 on 2026-11-13 and passed the stable portal
  gate. H4 was accepted at 08:17:21, then returned `test_failed` at 08:17:42
  with step state `passed/failed/pending` and error `WIFI_NO_IP_ADDRESS`.
  The target Wi-Fi association succeeded, but no DHCP address arrived within
  20 seconds. MQTT and commit were not reached. The provisioning-AP WLAN
  log showed nine security-layer rebuilds and no 8003 driver disconnect.
  Status access to `192.168.4.1` was lost at 08:18:16 and the runner wrote
  FAIL at 08:18:30.
- `provisioning_acceptance.ps1` previously kept polling after observing
  `test_failed`, so the real DHCP error was followed by a 60-second
  `test_passed` timeout. `Wait-ForState` now fails immediately on
  `test_failed` and reports the `code:field` error. The acceptance contract,
  host matrix, boot gate, and runner `ValidateOnly` checks all pass.
