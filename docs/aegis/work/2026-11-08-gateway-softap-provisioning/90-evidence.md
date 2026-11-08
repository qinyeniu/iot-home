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
