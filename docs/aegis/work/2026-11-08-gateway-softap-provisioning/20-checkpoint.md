# Gateway SoftAP Provisioning Checkpoint

## Current Todo

- Task 7: boot-path integration and safe fallback.

## Active Slice

- Not started. Wait for the next explicit implementation step.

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

## Blockers

- Hardware acceptance remains blocked until the active 8-hour COM6/COM7 soak
  finishes and the user explicitly approves a hardware window.

## Next Step

- Begin Task 7 with a failing default-OFF runtime-reference/static check.

## Drift Check

- Scope: Task 6 stayed inside the runtime owner; no `main.c` integration.
- Compatibility: default OFF build passes and excludes the runtime component.
- Retirement: only a verified explicit commit persists A/B config; failed saves
  keep the old bundle and SoftAP available.
- Decision: `continue`.

## Resume State Hint

- Re-read this checkpoint, the parent plan, and the latest daily handoff before
  resuming.
