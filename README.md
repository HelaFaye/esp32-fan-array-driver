# ESP32 Fan Array Driver

Firmware for a modular fan-array controller for active cooling of AMD Instinct MI50
hardware, built around an ESP32-S3 that owns local fan PWM, tachometer capture and
RPM control. Host software is not part of the real-time cooling safety loop.

## Branches

`main` is a bootstrap branch: it holds only this README and `AGENTS.md`. The firmware,
tests, CI and design documents live on work branches until they are merged:

| Branch | Contents |
|---|---|
| [`wip/fan-rpm-controller`](https://github.com/HelaFaye/esp32-fan-array-driver/tree/wip/fan-rpm-controller) | Active V1 work: the four-port ESP32-S3 hub firmware, portable RPM/phase controller, fan-hub SPI protocol, native tests and qemu_esp32 CI |
| [`wip/fan-audio-capture-tools`](https://github.com/HelaFaye/esp32-fan-array-driver/tree/wip/fan-audio-capture-tools) | Host tools for fan acoustic capture analysis |
| [`wip/protocol-qemu-mvp`](https://github.com/HelaFaye/esp32-fan-array-driver/tree/wip/protocol-qemu-mvp) | Earlier protocol/QEMU groundwork, superseded by `wip/fan-rpm-controller` |

The earlier plan for a COBS-framed node fanbus with a deterministic virtual-node harness
was dropped: that code was added in `a08ef9b` and removed in `b8b685b`, and no branch
implements it. Its specification remains as `docs/PROTOCOL.md`; on
`wip/fan-rpm-controller` it is marked unimplemented.

## Current design (on `wip/fan-rpm-controller`)

The V1 hub is a direct-wired four-fan controller on an ESP32-S3 SuperMini carrier:

- **Core 1** runs a pinned real-time control task: LEDC PWM (25 kHz, 10-bit), PCNT and
  GPIO-interrupt tach timestamps, and a fixed-point per-fan RPM PI controller with
  startup qualification, tach timeout/recovery and an update-gap watchdog. The task is
  subscribed to the ESP-IDF Task Watchdog, which resets the chip if it hangs.
- **Core 0** handles host protocol, housekeeping and logging. A fan-hub SPI protocol
  (fixed 64-byte frames, CRC-16, leases) exists for optional remote modules.
- Outputs stay disabled in the default build until a measured fan and board profile is
  configured.

Layout on that branch: `main/` (application), `components/` (controller, LEDC and MCPWM
PWM backends, tach, timing, fan-hub SPI), `tests/` (host-native C tests), `qemu/` (QEMU boot checks and
QEMU-only fixtures), `ci/`, `docs/`, and `qemu_esp32/` (pinned emulator submodule).
See its [README](https://github.com/HelaFaye/esp32-fan-array-driver/blob/wip/fan-rpm-controller/README.md),
[progress log](https://github.com/HelaFaye/esp32-fan-array-driver/blob/wip/fan-rpm-controller/docs/PROGRESS.md)
and [validation plan](https://github.com/HelaFaye/esp32-fan-array-driver/blob/wip/fan-rpm-controller/docs/VALIDATION.md).

No fan connector pinout, output stage, fan-safe duty cycle or physical performance claim
is final. Those need the actual fan datasheets, measured board details and hardware
validation.

## Engineering constraints

1. Fan PWM and tachometer operation must continue without USB, desktop software, or a
   working link to any coordinator.
2. A command is not applied until the controller reports the applied state.
3. Commanded PWM and measured RPM remain separate values.
4. A missing tach signal is a fault indication, not proof that the fan is stopped or healthy.
5. Simulated values are always labelled as simulated.
6. Physical cooling safety, signal integrity, EMC and thermal performance require
   measurement; QEMU only validates digital firmware behavior.
