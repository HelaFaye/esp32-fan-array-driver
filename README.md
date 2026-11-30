# ESP32 Fan Array Driver

Firmware and protocol software for a centrally coordinated, distributed fan array
intended for active cooling of AMD Instinct MI50 hardware.

The system is designed around an ESP32-S3 master and autonomous fan-controller nodes.
The master coordinates fan zones and aggregates telemetry; each node owns its local
PWM generation, tachometer capture, and communications-loss response. Host software
is not part of the real-time cooling safety loop.

## Current status

This repository is being initialized. The first milestone is a hardware-independent
protocol and deterministic virtual-node test harness, followed by an ESP32-S3 firmware
integration that can run under [qemu_esp32](https://github.com/HelaFaye/qemu_esp32).

No electrical interface, fan connector pinout, output stage, fan-safe duty cycle, or
physical performance claim is finalized by this initial scaffold. Those require the
actual fan datasheets, measured board details, and hardware validation.

## Development layers

- `protocol/`: versioned wire-format definitions and frame codec.
- `src/`: ESP-IDF firmware, transport abstraction, master state machine, and safety policy.
- `sim/`: independent virtual-node implementation and deterministic fault injection.
- `tests/`: host-native protocol, state-machine, and integration tests.
- `docs/`: architecture decisions, protocol specification, safety requirements, and validation plan.
- `qemu_esp32/`: pinned QEMU test backend (submodule), used by integration tests once the firmware target is established.

## Engineering constraints

1. Node-local PWM and tachometer operation must continue without USB, desktop software,
   or a functioning master communications link.
2. A command is not considered applied until the node reports the applied state.
3. Commanded PWM and measured RPM remain separate telemetry values.
4. A missing tach signal is a fault indication, not proof that the fan is stopped or healthy.
5. Simulated values are always labelled as simulated.
6. Physical cooling safety, signal integrity, EMC, and thermal performance require
   measurement; QEMU only validates digital firmware behavior.

## Planned first milestone

1. Define a versioned, bounded, CRC-protected frame format.
2. Implement an independent node model with deterministic virtual time.
3. Implement master discovery, setpoint, telemetry, heartbeat, timeout, and fault handling.
4. Build the ESP32-S3 firmware against ESP-IDF.
5. Run protocol integration tests against the firmware in qemu_esp32.
6. Only then choose and validate the physical bus/transceiver and fan-output hardware.

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), [docs/PROTOCOL.md](docs/PROTOCOL.md),
and [docs/VALIDATION.md](docs/VALIDATION.md).
