# Gateway SoftAP Provisioning Hardware Acceptance

## Status

Not executed. A real hardware window requires an explicit user confirmation
that names the authorized device and ports. Until then, do not flash, open
COM6/COM7, or reboot the gateway or server.

The 8-hour soak process PID `35396` has ended. Records for the planned run are
in this document; they are not evidence that the run happened.

## Artifacts Under Test

| Variant | Binary | Size | SHA256 |
| --- | --- | ---: | --- |
| Default OFF | `build/iot-home-gateway.bin` | 1,462,720 B | `9924AB2DE8E86407E41078A127440FE8E03266D1AD63DC3FC4F545C3907A9BE4` |
| Provisioning ON | `build-prov/iot-home-gateway.bin` | 1,543,808 B | `9242F7A3946075BF0A76AEFEFC13C5583F8729B0D686AAFB0E8724F352F52AE9` |

Use the ON image for acceptance. Use only `app-flash` to preserve the existing
bootloader, partition table, and non-application NVS contents.

Prohibited in this run:

- `erase-flash`, full-chip erase, NVS erase, or partition-table rewrite.
- Opening COM6/COM7 before the hardware window is explicitly authorized.
- Printing, copying into documentation, or screenshotting Wi-Fi or MQTT
  passwords.
- Restarting the Linux server as part of the gateway test.

## Preflight

Run these checks immediately before the authorized window:

1. Confirm that no soak process is running and that the last COM6/COM7 log write
   is `2026-11-08 17:44`.
2. Re-run `firmware/gateway/tests/run_provisioning_host_tests.ps1`; require
   12/12 PASS.
3. Run `verify_provisioning_page.ps1` and
   `verify_provisioning_boot_gate.ps1`; require both contracts to pass.
4. Recompute the SHA256 of the ON image and compare it with the table above.
5. Confirm the ON `compile_commands.json` includes
   `iot_provisioning_runtime`, the ON MAP reference count is 1310, and the
   default OFF MAP reference count is 0.
6. Prepare a 2.4 GHz test SSID, a reachable MQTT broker, and a deliberately
   unreachable MQTT port for the failure case. Keep credentials out of shell
   history and logs.

## Acceptance Cases

### H1: First-boot provisioning entry

- Start the ON image with no valid A/B product bundle.
- Expect `IoT-Home-XXXX`, where `XXXX` is derived from the MAC suffix.
- Expect the AP to be open and the HTTP page to load from the AP interface.
- Expect no normal Zigbee, MQTT, or local-control startup while provisioning is
  active.

### H2: API and page contract on hardware

- Load `/` and call `/api/provision/status`.
- Require a real page response with `Cache-Control: no-store`.
- Require status, test, commit, and cancel requests to use the four real API
  endpoints and return JSON without credentials.

### H3: Failed or cancelled candidate configuration

- Submit an invalid Wi-Fi credential or an unreachable MQTT broker.
- Verify the page reports `test_failed` and leaves commit disabled.
- Start another test and cancel it while queued or testing.
- Let one test reach the 20-second phase timeout.
- After each failure/cancel/timeout, reboot only inside the authorized window
  and verify that the device returns to provisioning. This proves the RAM-only
  candidate was not committed.

### H4: Successful test without commit

- Submit valid Wi-Fi and MQTT settings.
- Require state `test_passed`, with the temporary MQTT client disconnected after
  success.
- Reboot before commit and verify that the device still enters provisioning.
- Do not treat a successful test as persistence.

### H5: Explicit commit and reboot

- From `test_passed`, call `/api/provision/commit` with the current `test_id`.
- Require a successful JSON response before the delayed reboot.
- Require the device to reboot after the response flush.
- On the next boot, verify the normal gateway path starts and the provisioning
  AP is absent.
- Verify Wi-Fi/MQTT connectivity through the existing normal gateway telemetry,
  not by printing credentials.

### H6: A/B readback

- Reboot once more inside the authorized window.
- Verify that the valid A/B bundle is loaded again and the normal path starts
  without showing the provisioning AP.
- Record the boot logs and normal gateway startup markers; redact any secret
  material.

### H7: Credential handling

- Inspect serial logs, HTTP response bodies, screenshots, and local evidence
  files.
- Require no Wi-Fi or MQTT password in any of them.
- Require production logs to contain only error names, state, test IDs, and
  non-secret diagnostics.

## Evidence to Capture

- Timestamped OFF/ON artifact sizes and SHA256 values.
- Host matrix, page contract, and boot-gate contract output.
- SoftAP SSID, page screenshots, and API JSON with secrets excluded.
- Serial logs for failure/cancel/timeout, successful commit, delayed reboot, and
  A/B readback.
- Explicit statement of every port opened and every flash command executed.
- Final decision: PASS, FAIL, or BLOCKED with the exact failed case.

## Rollback

- Stop testing immediately on a boot loop, normal-path failure after commit, or
  evidence of secret leakage.
- Do not erase NVS. Restore the default OFF image with `app-flash` only, after
  confirming the authorized port and recording the attempted ON artifact hash.
- Keep the previous A/B bundle intact for postmortem inspection.
- Report the failure to the user before any second hardware attempt.
