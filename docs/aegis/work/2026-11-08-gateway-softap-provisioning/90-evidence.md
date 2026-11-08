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
