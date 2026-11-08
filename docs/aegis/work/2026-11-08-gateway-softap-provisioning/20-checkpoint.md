# Gateway SoftAP Provisioning Checkpoint

## Current Todo

- Task 2: SoftAP identity and lifecycle.

## Active Slice

- Not started. Wait for the next explicit implementation step.

## Completed Todos

- Baseline and approved plan readback completed.
- Task 1: build switch and runtime skeleton completed.
- Host RED/GREEN completed.
- Gateway default OFF build completed.
- Gateway provisioning ON build completed.
- Provisioning host-test regression suite passed 9/9.

## Blockers

- Hardware acceptance remains blocked until the active 8-hour COM6/COM7 soak
  finishes and the user explicitly approves a hardware window.

## Next Step

- Begin Task 2 TDD with MAC validation and deterministic `IoT-Home-XXXX` SSID
  generation.

## Drift Check

- Scope: Task 1 only; no `main.c` hardware integration was added.
- Compatibility: default OFF build passes and excludes the runtime component.
- Retirement: no legacy path changed; no duplicate provisioning owner added.
- Decision: `continue`.

## Resume State Hint

- Re-read this checkpoint, the parent plan, and the latest daily handoff before
  resuming.
