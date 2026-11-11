# Gateway SoftAP Provisioning Checkpoint

## Current Todo

- Hardware acceptance is partially complete: H0-H3 checks passed, including
  two reboot persistence checks. Port mapping was re-confirmed: COM6 is the
  gateway and COM7 is node B. H4/H5 still need user input; H6/H7 remain pending.

## Active Slice

- Suspended after the DHCP fix and first provisioning boot. Do not switch the
  host PC WLAN; hand wireless-side tests to the user.

## Completed Todos

- Baseline and approved plan readback completed.
- Task 1: build switch and runtime skeleton completed.
- Host RED/GREEN completed.
- Gateway default OFF build completed.
- Gateway provisioning ON build completed.
- Provisioning host-test regression suite passed 9/9.
- Task 2 design review completed against the SoftAP API, session, HTTP, Wi-Fi
  integration, and local credential documents.
- Task 2: deterministic SSID generation, invalid-argument handling, and open
  APSTA lifecycle completed.
- Task 2 host RED/GREEN completed.
- Task 2 default OFF and provisioning ON builds completed.
- Task 3: embedded page, HTTP server, AP-only socket binding, and API route
  contract completed.
- Task 3 host/page/browser RED-GREEN verification completed.
- Task 3 default OFF and provisioning ON builds completed.
- Task 4: static command queue, serialized worker, candidate Wi-Fi lifecycle,
  stale event rejection, timeout mapping, and rollback completed.
- Task 4 host RED/GREEN and analyzer verification completed.
- Task 4 default OFF and provisioning ON builds completed.
- Task 5: candidate MQTT config snapshot, MQTT event command, temporary client,
  20-second CONNACK timeout, success teardown, and failure rollback completed.
- Task 5 host RED/GREEN and analyzer verification completed.
- Task 5 default OFF and provisioning ON builds completed.
- Task 6: `/commit` bundle mapper, A/B persistence callback, failure retention,
  and delayed reboot completed.
- Task 6 host RED/GREEN and analyzer verification completed.
- Task 6 default OFF and provisioning ON builds completed.
- Task 7: default-OFF boot gate, missing/corrupt-config provisioning entry, and
  safe normal-path fallback completed.
- Task 7 static RED/GREEN and OFF/ON map/build verification completed.
- Task 8 host matrix passed 12/12 with `-Wall -Wextra -Werror -fanalyzer
  -DNDEBUG`.
- Task 8 page contract and boot-gate contract passed.
- Task 8 final OFF/ON builds passed; size, SHA256, and runtime MAP references
  recorded.
- Hardware acceptance runbook added with authorization gate, H1-H7 cases,
  evidence-redaction rules, `app-flash`-only boundary, and rollback procedure.
- 2026-11-10 hardware window: ON image flashed to COM6 with `app-flash`.
- 2026-11-10 RED/GREEN: added a boot-gate contract for `CONFIG_LWIP_DHCPS` and
  enabled the DHCP server required by the SoftAP.
- 2026-11-10 H1 passed at the serial/boot level: DHCP on `192.168.4.1`, open
  `IoT-Home-90DD`, normal gateway startup deferred.
- 2026-11-10 client smoke helper and its static safety contract completed.
- 2026-11-10 H7 static guard completed: production provisioning and product
  config sources are checked for direct logging primitives, and the host
  matrix now passes 17/17 including `secret_logging`, `acceptance_script`,
  `http_fallbacks`, and `post_commit_script`.
- 2026-11-10 worker maintainability split completed: credential clearing,
  failure recording, and STA save/restore moved to a support module; the main
  worker dropped from 894 to 800 lines and OFF/ON builds passed.
- 2026-11-10 worker support host coverage added for secret clearing, failure
  field mapping, and STA save/restore through minimal ESP platform stubs.
- 2026-11-10 provisioning page Playwright regression passed on desktop and
  mobile viewports with mocked APIs and no browser errors.
- 2026-11-10 user-side acceptance script completed with phased H2/H3/H4/H5
  modes, SecureString prompts, local redacted logs, and a WLAN-mutation ban
  enforced by the host contract.
- 2026-11-10 H2 passed on hardware: page and status returned HTTP 200 with
  `Cache-Control: no-store`; initial state was `waiting`.
- 2026-11-10 H3 passed twice on hardware: failure mapped to
  `WIFI_ASSOC_TIMEOUT:wifi_ssid`, cancel returned to `waiting`, and both
  post-reboot checks remained in provisioning with commit disabled.
- 2026-11-10 H4/H5 were blocked before HTTP: WPA2 password failed local 8-63
  byte validation, and the selected MQTT TLS mode is unsupported by this MVP.
- 2026-11-10 acceptance helper input recovery improved: Wi-Fi password retries
  up to three times; selecting MQTT TLS warns and re-prompts instead of ending
  the phase.
- 2026-11-10 `CompleteFlow` added: one invocation runs H4, prompts for the
  reboot, verifies non-persistence, reuses the in-memory candidate, and runs H5.
- 2026-11-10 first `CompleteFlow` run hit an 8-second initial status timeout;
  read-only page/status GETs now retry up to the configured 45-second window,
  while POSTs remain single-shot.
- 2026-11-10 post-commit script added for H6/H7: verifies the provisioning AP
  is absent, captures two normal boots from COM6, checks A/B/Wi-Fi/gateway
  markers, and scans all logs for credential field names.
- 2026-11-10 at 22:59 the AP was absent from a normal-Wi-Fi scan, but no serial
  capture has confirmed a normal boot yet.
- 2026-11-10 at 23:06 the full post-commit script could not open COM6 because
  Windows only enumerated COM1/COM2/COM8/COM9. H6 is blocked on restoring the
  gateway's USB/power connection.
- 2026-11-10 provisioning HTTP internal-error fallbacks now return JSON with
  no-store instead of ESP-IDF HTML errors; the static guard is in the 17/17
  host matrix and OFF/ON builds passed.
- 2026-11-11 cross-day hardware check: COM6 gateway and COM7 node B are both
  enumerated. A passive COM6 capture shows `iot-home-gateway`, no usable A/B
  bundle, DHCP on `192.168.4.1`, and provisioning mode active.
- 2026-11-11 post-commit script fixed to use passive capture, handle empty
  captures, and return INCOMPLETE when serial is skipped.
- 2026-11-12 COM6 gateway was captured again: `iot-home-gateway`, no A/B
  bundle, DHCP `192.168.4.1`, provisioning active. H4/H5 remain blocked on the
  user's WLAN switch.

## Blockers

- H4/H5 still require the user to connect the host to `IoT-Home-90DD`: an
  8-63 byte WPA2 password (or open network) and `mqtt_tls=false`. H6/H7 require
  a successful commit first.

## Next Step

- Rerun `SuccessNoCommit`, verify after reboot, then rerun `Commit` with plain
  MQTT. The agent must not change the host PC WLAN.

## Drift Check

- Scope: Task 8 added the host-test runner; 2026-11-10 added the H7 static
  logging guard and a behavior-preserving worker support extraction. Runtime
  behavior did not change.
- Compatibility: default OFF build passes and excludes the runtime component.
- Retirement: valid bundle uses the existing normal gateway path; provisioning
  returns immediately without constructing normal Wi-Fi/MQTT/Zigbee services.
- Decision: `handoff`.

## Resume State Hint

- Re-read this checkpoint, the parent plan, and the latest daily handoff before
  resuming.
