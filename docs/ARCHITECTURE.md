# Architecture and implementation boundaries

_Status: first prototype; protocol and transport choices are provisional._

## System responsibilities

The initial topology is one ESP32-S3 master and one or more autonomous fan nodes.

- **Master:** configuration authority, node polling, setpoint distribution, telemetry aggregation, fault reporting, and the desktop/web interface boundary.
- **Fan node:** local PWM generation, tachometer capture, startup behavior, stall detection, local temperature acquisition, and communications-loss fallback.
- **Host application:** configuration, visualization, logging, and firmware maintenance. It is not in the real-time cooling loop.

The remote node must continue its configured local cooling policy after USB loss, host shutdown, master reset, or bus interruption. The node owns the watchdog and the fallback output policy.

## Initial transport evaluation

| Candidate | Strengths | Cost / concern for this prototype |
|---|---|---|
| Half-duplex RS-485 | UART peripheral, inexpensive transceivers, multidrop bus, straightforward request/response scheduling, byte stream maps directly to QEMU UART | Master must control transceiver direction; termination, bias, common-mode range, protection, topology, and cable limits need electrical design |
| Classical CAN / TWAI | Hardware arbitration, prioritized identifiers, error confinement, mature multi-node bus behavior | ESP32-S3 requires an external transceiver; classical CAN payload is limited to 8 bytes, so the proposed messages need segmentation or redesign; the pinned QEMU target has no documented TWAI bus model |
| I2C | Low-cost, familiar, easy on a short PCB | Less suitable for long cable runs and motor-noisy wiring; bus capacitance and pull-up budgets constrain topology |

**Provisional prototype direction: UART framing intended for a future half-duplex RS-485 transport.** This is a software-interface decision, not an approved wiring design. The current firmware uses UART1 as a test byte stream. It does not yet enable RS-485 half-duplex mode, toggle a DE/RE signal, define a connector, or drive a transceiver.

The wire protocol is kept separate from the ESP-IDF UART driver so a future transport can replace it. Revisit CAN if actual node count, cable length, latency, or fault-containment requirements justify the additional framing work.

## Node addressing and discovery

Address 0 is reserved for the master, 1–254 are unicast node addresses, and 255 is reserved for broadcast. A node only responds to requests addressed to its own ID. Broadcast commands must never cause simultaneous replies.

The initial implementation does not perform collision-prone broadcast discovery. The master probes a configured address list with unicast PING requests and validates each node's protocol version and capabilities. Unique node-ID provisioning remains a hardware/configuration requirement.

The initial software test fixture uses node ID 1 and two simulated zones. Those are test values, not a finalized array size or hardware channel count.

## Firmware and emulator boundary

The ESP-IDF firmware's protocol codec is portable C. sim/fanbus.py is an independently implemented Python peer/model; it does not call the C codec. QEMU boots the real ESP32-S3 application and connects its UART1 endpoint to that Python peer.

The qemu_esp32 submodule is pinned to commit f8b51cd6bce781f9f3cf52ae6427e4218fc18f7e. Its board documentation currently lists UART serial access and RMT TX emulation, but LEDC only retains register writes and does not put a PWM waveform on GPIO. Therefore this milestone does not claim to validate PWM waveform timing.

## Explicitly not frozen

- SuperMini GPIO assignments or UART pin mux.
- RS-485 transceiver, DE/RE logic, termination, bias, connector, cable, or power distribution.
- Fan power output stage, PWM polarity, frequency, pull-up voltage, or duty interpretation.
- Safe fallback duty for any real fan.
- Fan-node MCU, node PCB, sensor topology, or thermal limits.
- Maximum supported physical node count or bus length.

Those decisions require the actual board revision, fan datasheets, power design, and measurements. Do not infer them from the QEMU test fixture.
