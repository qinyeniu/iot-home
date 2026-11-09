# Gateway SoftAP Provisioning Checkpoint

## Current Todo

- Task 8 verification and handoff is complete; only the authorized hardware
  acceptance window remains.

## Active Slice

- Completed. Do not flash or access COM6/COM7 until the user explicitly
  authorizes a hardware window.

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

## Blockers

- Hardware acceptance remains blocked until the user explicitly approves a
  hardware window.

## Next Step

- Begin hardware acceptance only after explicit authorization, following
  `30-hardware-acceptance.md`.

## Drift Check

- Scope: Task 8 added the host-test runner and documentation/evidence only; no
  runtime behavior changed.
- Compatibility: default OFF build passes and excludes the runtime component.
- Retirement: valid bundle uses the existing normal gateway path; provisioning
  returns immediately without constructing normal Wi-Fi/MQTT/Zigbee services.
- Decision: `handoff`.

## Resume State Hint

- Re-read this checkpoint, the parent plan, and the latest daily handoff before
  resuming.
