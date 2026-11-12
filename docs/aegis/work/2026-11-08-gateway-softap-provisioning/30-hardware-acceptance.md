# Gateway SoftAP Provisioning Hardware Acceptance

## Status

Partially executed on 2026-11-10 after explicit hardware authorization.
The ON image was written to COM6 with `app-flash`, entered provisioning mode,
and started DHCP on `192.168.4.1`. The gateway broadcasts the open
`IoT-Home-90DD` SoftAP.

Case H1 passed at the serial/boot level. H2 and H3 passed through the user-run
acceptance script, including two reboot persistence checks. H4/H5 were blocked
before HTTP by local input validation, and H6/H7 remain pending. The user
explicitly prohibited the agent from switching the host PC WLAN, disconnecting
its network, or modifying wireless profiles because that can break the agent
connection.

Current hardware state: COM6 runs the ON image with no valid A/B product
bundle, so normal gateway startup remains deferred and the provisioning SoftAP
remains active.

## Artifacts Under Test

| Variant | Binary | Size | SHA256 |
| --- | --- | ---: | --- |
| Default OFF | `build/iot-home-gateway.bin` | 1,468,400 B | `7E6BBA591B8B29D4927745E7B45734F9E3649F9728F10CAA0F9FBD69EA4EF28F` |
| Provisioning ON | `build-prov/iot-home-gateway.bin` | 1,549,488 B | `8770D3DA91F2D51E3D382F5F6AB0521C2737A676DB9873CADD0753FABB105D4C` |

Provisioning AP reconnect-resilience candidate, built but not flashed on
2026-11-12:

| Variant | Binary | Size | SHA256 |
| --- | --- | ---: | --- |
| Provisioning ON + 4 AP slots + 802.11b/g | `build-prov/iot-home-gateway.bin` | 1,550,768 B | `FEDE380BE6D6867F9EC03AD79E7A67EEFF7DC0DCCD9EBDCE0545B802AB95FE03` |

Use the ON image for acceptance. Use only `app-flash` to preserve the existing
bootloader, partition table, and non-application NVS contents.

Prohibited in this run:

- `erase-flash`, full-chip erase, NVS erase, or partition-table rewrite.
- Opening COM6/COM7 before the hardware window is explicitly authorized.
- Switching or disconnecting the host PC WLAN, or changing its saved wireless
  profile connection modes.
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
6. Ask the user to prepare and operate the client device. Prepare a 2.4 GHz
   test SSID, a reachable MQTT broker, and a deliberately unreachable MQTT port
   for the failure case. Keep credentials out of shell history and logs.

## Acceptance Cases

### H1: First-boot provisioning entry

- Start the ON image with no valid A/B product bundle.
- Expect `IoT-Home-XXXX`, where `XXXX` is derived from the MAC suffix.
- Expect the AP to be open and the HTTP page to load from the AP interface.
- Expect no normal Zigbee, MQTT, or local-control startup while provisioning is
  active.

### H2: API and page contract on hardware

- User action only. Do not switch the agent host WLAN.
- Load `/` and call `/api/provision/status`.
- Require a real page response with `Cache-Control: no-store`.
- Require status, test, commit, and cancel requests to use the four real API
  endpoints and return JSON without credentials.
- After connecting the client device manually, run:
  `powershell -ExecutionPolicy Bypass -File tools\tests\provisioning_client_smoke.ps1`.
  This helper only reads the current SSID and issues HTTP GET requests; it
  never connects, disconnects, adds, deletes, or modifies WLAN profiles.
- The broader user-run helper is
  `tools/tests/provisioning_acceptance.ps1`. It supports `ReadOnly`, `Failure`,
  `SuccessNoCommit`, `Commit`, and `VerifyProvisioning` modes, prompts for
  credentials with `SecureString`, and writes redacted logs under
  `tools/tests/logs/`.

### H3: Failed or cancelled candidate configuration

- User action only. The user reports resulting states and non-secret error
  codes back to the agent.
- Submit an invalid Wi-Fi credential or an unreachable MQTT broker.
- Verify the page reports `test_failed` and leaves commit disabled.
- Start another test and cancel it while queued or testing.
- Let one test reach the 20-second phase timeout.
- After each failure/cancel/timeout, reboot only inside the authorized window
  and verify that the device returns to provisioning. This proves the RAM-only
  candidate was not committed.
- The helper's `Failure` mode covers invalid association/timeout and cancel;
  run `VerifyProvisioning` after the user reboots the gateway.

### H4: Successful test without commit

- User action only.
- Submit valid Wi-Fi and MQTT settings.
- Require state `test_passed`, with the temporary MQTT client disconnected after
  success.
- Reboot before commit and verify that the device still enters provisioning.
- Do not treat a successful test as persistence.
- The helper's `SuccessNoCommit` mode performs the positive test and leaves the
  decision not to commit explicit; run `VerifyProvisioning` after reboot.

### H5: Explicit commit and reboot

- User action only. The agent may inspect COM6 boot logs after the user reports
  the commit attempt.
- From `test_passed`, call `/api/provision/commit` with the current `test_id`.
- Require a successful JSON response before the delayed reboot.
- Require the device to reboot after the response flush.
- On the next boot, verify the normal gateway path starts and the provisioning
  AP is absent.
- Verify Wi-Fi/MQTT connectivity through the existing normal gateway telemetry,
  not by printing credentials.
- The helper's `Commit` mode performs the explicit final commit only after the
  positive test reaches `test_passed`.
- `CompleteFlow` combines H4, the manual reboot non-persistence check, and H5
  with one credential prompt while preserving the same WLAN safety boundary.

### One-shot user runner after Wi-Fi switch

- User entry point:
  `tools\tests\run_provisioning_after_wifi_switch.cmd`.
- It refuses to start unless the host is already connected to `IoT-Home-*`.
- It runs H4/H5 through `CompleteFlow`, then waits for the gateway to return
  with fresh provisioning state after the user-triggered reboot.
- After H5 commit, the user manually switches back to normal Wi-Fi. The runner
  detects that switch and executes the post-commit H6/H7 script automatically.
- Non-secret MQTT fields default to `8.163.110.27:1883`, `iot_user`, plain
  MQTT, and `gw-001`; the user is prompted only for the MQTT password.
- Preflight checks `COM6` and Python `pyserial` before prompting for
  credentials, and the plain-MQTT choice no longer requires a TLS prompt.
- Portal preflight waits up to 180 seconds for `IoT-Home-*`, a host IPv4 in
  `192.168.4.x`, and a valid status JSON response that remains stable for five
  seconds. It never prompts for credentials or starts H4/H5 before this gate.
- The runner invokes child PowerShell directly in the current console so
  `Read-Host -AsSecureString` keeps a valid interactive input handle. Secure
  input failures are reported explicitly instead of surfacing `句柄无效`.
- It only reads `netsh wlan show interfaces`; it never connects, disconnects,
  adds, deletes, or changes a wireless profile.
- Machine-readable result:
  `tools\tests\logs\provisioning-wifi-switch-result-*.json`.

### H6: A/B readback

- User action for the client-side check; the agent may inspect serial startup
  markers only.
- Reboot once more inside the authorized window.
- Verify that the valid A/B bundle is loaded again and the normal path starts
  without showing the provisioning AP.
- Record the boot logs and normal gateway startup markers; redact any secret
  material.

### H7: Credential handling

- Both parties inspect only their own artifacts. The user must not send
  passwords to the agent.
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

## Current Evidence

- App flash: only `0x00010000` was written; data hash verified.
- Boot: `No usable A/B product bundle (ESP_ERR_NOT_FOUND)`.
- Network: `DHCP server started on interface WIFI_AP_DEF with IP:
  192.168.4.1`.
- Startup: `Provisioning mode active; normal gateway startup deferred`.
- SSID scan: `IoT-Home-90DD`, open authentication, 2.4 GHz, BSSID
  `98:88:e0:70:90:dd`.
- Client page and API interaction: not executed by the agent.
- Client helper: contract passed; it refuses to issue HTTP requests unless the
  current SSID starts with `IoT-Home-`. `-ValidateOnly` and the SSID guard were
  verified without changing the host WLAN.
- Host protection: temporary Windows WLAN profiles were removed; the original
  `CU_0D84_5G` connection was restored. No Wi-Fi or MQTT password was changed
  or read.
- H7 static guard: production provisioning and product-config sources contain
  no direct logging primitives. Hardware serial/HTTP evidence remains pending
  with the other user-operated wireless cases.
- Later 2026-11-10 maintainability build: the new ON artifact was built locally
  but not flashed. COM6 remains on the previously recorded ON image.
- H2 PASS: page HTTP 200 with `Cache-Control: no-store`, status HTTP 200,
  initial `waiting`, commit disabled.
- H3 failure/timeout PASS: `test_failed`, `WIFI_ASSOC_TIMEOUT:wifi_ssid`, commit
  disabled.
- H3 cancel PASS: API returned to `waiting/idle/idle/idle`.
- H3 reboot persistence PASS twice: each reboot still entered provisioning with
  `waiting` and `can_commit=False`.
- H4 blocked before HTTP: the local helper rejected a WPA2 password outside the
  required 8-63 UTF-8 byte range.
- H5 blocked before HTTP: the selected MQTT TLS mode is not supported by this
  MVP. Retry with `mqtt_tls=false`.
- The helper now retries an invalid WPA2 password up to three times and
  re-prompts after a TLS `Y` selection.
- The acceptance logs contain no password values; the only matching text is the
  generic password-length error.
- New local-only error-fallback build: OFF 1,468,400 B and ON 1,549,584 B.
  Neither was flashed; COM6 still runs the earlier ON image tested for H2/H3.
- The first `CompleteFlow` attempt saw an initial status HTTP timeout and did
  not submit credentials. Read-only requests now retry within a 45-second
  window; write requests remain single-shot.
- The 22:59 normal-Wi-Fi scan found no `IoT-Home-*` AP (5 visible networks),
  but normal boot is not yet confirmed because serial capture was skipped.
- At 23:06 the full post-commit capture failed because COM6 was absent; the host
  enumerated only COM1/COM2/COM8/COM9. Restore USB/power and confirm COM6 before
  retrying H6.
- 2026-11-11 port mapping re-confirmed: COM6 is `iot-home-gateway`; COM7 is
  `iot-home-switch-node`. Passive COM6 capture shows no A/B bundle, DHCP
  `192.168.4.1`, and `Provisioning mode active`.
- 2026-11-12 repeat COM6 capture confirmed the same provisioning state. No
  commit has been persisted and H4/H5 are still pending.
- The post-commit helper now uses passive capture, rejects empty logs, and
  returns INCOMPLETE for `-SkipSerial`; H6 remains blocked until H4/H5 commit.
- 2026-11-12: added the one-shot Wi-Fi-switch runner, automatic H4 reboot
  detection, and a runner contract in the host matrix (18/18 PASS). No real
  wireless acceptance, serial access, flashing, or WLAN change was performed.

## Rollback

- Stop testing immediately on a boot loop, normal-path failure after commit, or
  evidence of secret leakage.
- Do not erase NVS. Restore the default OFF image with `app-flash` only, after
  confirming the authorized port and recording the attempted ON artifact hash.
- Keep the previous A/B bundle intact for postmortem inspection.
- Report the failure to the user before any second hardware attempt.
