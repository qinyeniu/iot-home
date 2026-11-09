# Gateway SoftAP Provisioning Reflection

## Outcome

Task 1 through Task 8 are complete for the default-OFF SoftAP provisioning MVP.
The runtime remains the sole hardware owner and the normal gateway path is
unchanged unless the CMake option is explicitly enabled.

## Evidence

- Host matrix: 12/12 passed with `-std=c11 -Wall -Wextra -Werror -fanalyzer
  -DNDEBUG`.
- Page and boot-gate contracts passed.
- Final OFF binary: 1,468,400 B; runtime MAP references: 0.
- Final ON binary: 1,549,488 B; runtime MAP references: 1310.
- Hardware bring-up exposed the missing SoftAP DHCP server; it was fixed and
  locked by a static contract test.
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
- Do not switch or disconnect the host WLAN during hardware acceptance. The
  hardware authorization does not include control of the agent host's network;
  hand SoftAP/page/client tests to the user.
