# Gateway SoftAP Provisioning Checkpoint

## Current Todo

- Hardware acceptance is partially complete: H1 passed; H2-H7 require the user
  to operate the client device.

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
  matrix now passes 15/15 including `secret_logging` and `acceptance_script`.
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

## Blockers

- H2-H7 are blocked on manual user interaction. The agent must not change the
  host PC WLAN or its saved wireless profiles.

## Next Step

- Wait for the user's non-secret observations from `IoT-Home-90DD` and continue
  only from an authorized serial/log side.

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
