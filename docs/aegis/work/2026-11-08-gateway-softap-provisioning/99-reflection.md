# Gateway SoftAP Provisioning Reflection

## Outcome

Task 1 through Task 8 are complete for the default-OFF SoftAP provisioning MVP.
The runtime remains the sole hardware owner and the normal gateway path is
unchanged unless the CMake option is explicitly enabled.

## Evidence

- Host matrix: 12/12 passed with `-std=c11 -Wall -Wextra -Werror -fanalyzer
  -DNDEBUG`.
- Page and boot-gate contracts passed.
- OFF binary: 1,462,720 B; runtime MAP references: 0.
- ON binary: 1,543,808 B; runtime MAP references: 1310.
- No flash, no COM6/COM7 access, and no gateway or server reboot.

## Decisions

- Keep test credentials in RAM and persist only through explicit `/commit`
  after a passing test.
- Preserve the existing valid-bundle normal startup path.
- Defer hardware acceptance until explicit authorization.

## Follow-Up

- Split the 894-line runtime worker into Wi-Fi and MQTT submodules before adding
  more provisioning behavior.
- Run the real SoftAP/HTTP, candidate Wi-Fi/MQTT, commit reboot, A/B readback,
  and failure-recovery checks in an authorized hardware window using
  `30-hardware-acceptance.md`.
