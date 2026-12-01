# Firmware development plan

_Last updated: 2026-11-30_

## Governing project direction

The full MI50 cooling project remains simulator-first. Firmware is downstream M6 hardware integration and must implement the simulator/system handoff's model contracts. This branch is an owner-directed firmware substage; it does not move hardware ahead of the simulator's airflow, frequency-domain acoustics, thermal modeling or browser workbench.

The firmware plan must distinguish three different kinds of evidence:
- **Implemented and CI-verified:** source, native tests, ESP-IDF compilation and emulator boot.
- **Designed but not implemented:** documented architecture/protocol work without executable transport firmware.
- **Hardware-validated:** measurements made on the actual selected board, carrier and fans. No such physical validation is claimed yet.

## Product topology

- Final target: a dual-MCU Master Router consisting of an ESP32-S3 for I2SPI host/master clock and an ESP32-C5 for 5 GHz Wi-Fi 6, UI and network services, plus modular fan hubs.
- Each four-port fan hub is one selected SPI target on the I2SPI data bus. Its four fans remain locally controlled; the router sends bounded target/profile commands and receives lower-rate telemetry.
- Each hub's local controller owns its 1 kHz RPM/phase loop and fault response. Bus traffic must not become a per-millisecond PWM control loop or carry raw tach edges.
- First scale-out milestone: one hub on I2SPI, followed by **two four-port hubs (eight fans) on one chain**. Do not size the system from theoretical address-space limits; measure bus occupancy, selector timing, cable behavior, power and CPU headroom before scaling.
- The wired I2SPI fabric is the primary expansion path for larger arrays. ESP-NOW is an optional alternate for installations where a wired harness is impractical.
- Current development target: ESP32-S3 SuperMini on a carrier board. The SuperMini itself does not provide the 12 V fan rail, open-drain fan PWM buffers or per-port current protection.
- The Master Router S3-to-C5 interconnect is currently proposed as SPI with request/ready signaling; its electrical interface and 20 MHz target remain to be validated.

## Firmware milestones

| Stage | Scope | Status | Exit criteria |
|---|---|---|---|
| M6.0 | Baseline, ESP-IDF 5.5.6 and qemu_esp32 boot path | Passed | Reproducible CI and pinned emulator path |
| M6.1 | Portable per-fan speed/phase controller | Implemented; native CI passed | RPM derivation, startup qualification, stagger/off, PI, anti-windup, phase wrap/direction, timeout/recovery and watchdog tests |
| M6.2 | Four-port V1 LEDC + PCNT + GPIO timestamp path | Source integrated; ESP-IDF build and outputs-disabled QEMU boot passed | Physical waveform/tach validation and measured controller tuning remain open |
| M6.3 | Exact SuperMini + four-port carrier electrical profile | Proposed pin map only | Identify board revision; verify GPIO continuity, PWM/tach conditioning, fan rail, USB-C PD budget and per-port protection |
| M6.4 | Fan-hub SPI application protocol and portable codec | Complete; V1 frame/codec passed full CI run #54 | Fixed 64-byte frame, CRC, request/poll turnaround and opcode/status allocation frozen |
| M6.5 | Fan-hub endpoint command/lease engine and Core 0 SPI transport | Portable dispatcher + strict native tests passed; selector firmware profile in draft PR #5; QEMU selector READY qtest passed; ESP-IDF SPI-slave transport pending | Merge/bench-validate the ATtiny412 fan-hub selector and local S3 READY trace; add the ESP-IDF SPI-slave one-slot queue/Core 0 task, Core 1 mailbox, lease expiry independent of SPI traffic and full fan-hub endpoint QEMU tests |
| M6.6 | I2SPI selector nodes and Master Router S3 host | Architecture adopted; not implemented | I2C selector frames, one-hot target selection, SPI host driver, discovery/identity and one-hub transaction tests |
| M6.7 | Hub clock discipline and optional dedicated FAN_SYNC | Not started | Timestamp exchange, offset/uncertainty bounds and future-apply scheduling; add a separate sync conductor only if measured software timing is insufficient |
| M6.8 | Standalone host, curves and temperature inputs | Not started | USB host protocol, NVS curves, TMP102/NTC acquisition and local behavior after finite I2SPI lease expiry |
| M6.9 | Master Router S3+C5 and two-hub integration | Not started | Validate S3↔C5 request/ready link, two four-port hubs on one I2SPI chain, command/telemetry budgets, fault isolation and measured clock offset |
| M6.10 | Cross-hub acoustic phase and array scaling | Not started | Measure phase error and acoustic result; demonstrate two-chain behavior before any expansion toward 64 channels |
| M6.X | ESP-NOW alternate transport and PoE/Ethernet carrier | Optional architecture only | Authenticated wireless fallback; or compliant Ethernet PD, isolated power and separate fan-power distribution |

## V1 real-time controller contract

- **Core 0:** owns the fan-hub SPI-slave transport, portable request dispatcher, I2SPI lease/clock handling, USB host commands, local curves and temperature polling. It publishes complete target snapshots to Core 1 through a bounded FreeRTOS mailbox; it must never mutate Core 1 controller objects directly. Optional ESP-NOW is a secondary transport.
- **Core 1:** LEDC, PCNT/tach timestamp queue and speed/phase control task, nominal 1 kHz.
- One LEDC low-speed timer/channel per fan at 25 kHz and 10-bit resolution.
- One PCNT unit per fan counting falling tach edges; 1,000 ns default hardware glitch filter plus 2,000 µs default timestamp-ISR minimum-edge guard (configurable).
- GPIO negative-edge ISR records per-edge timestamps. The controller derives RPM from edge-index delta and measured elapsed time; it must not synthesize tach samples from the 1 kHz loop.
- One controller state per fan. Initial V1 assumes a shared characterization profile for four identical fans but maintains independent target RPM, phase target and startup delay.
- Mechanical phase correction remains disabled until blade count, tach-to-blade phase relationship and phase gain are characterized. Positive phase error means late/lagging and increases the speed request; negative means early/leading and decreases it. Target offsets must respect the two-pulse/revolution ambiguity and half-pitch bound.
- Local tach, watchdog and thermal safety behavior outrank remote or acoustic commands.
- Missing board, fan or tuning data must leave outputs disabled rather than selecting generic constants that merely appear safe.

## I2SPI and inter-hub contract

I2SPI v3 is the primary wired expansion path. The selector plane uses I2C; the selected target communicates over the shared SPI data bus. The reference topology uses one external ATtiny412 selector per target/hub and retains its hardware-gated active-low chip-select. For fan hubs, a dedicated `FAN_HUB_SELECTOR` firmware variant repurposes PA3 (normally the generic sensor-power-gate pin) as a local READY input; the fan-hub S3 drives this over a PCB trace. The selector reports the transaction-queue state in identity-status bit 4 and advertises support in bit 5. This selector-side implementation is in draft [SlimeVR-Tracker-ESP PR #5](https://github.com/HelaFaye/SlimeVR-Tracker-ESP/pull/5); it is not merged or hardware-validated. The companion QEMU selector-status model/qtest is implemented in [qemu_esp32 patch commit dcb8ace](https://github.com/HelaFaye/qemu_esp32/commit/dcb8ace2f4d570879ee8cf1c91d59affb2797a5c), but does not yet emulate the ESP-IDF SPI-slave queue or fan-hub application endpoint. The fan-hub application protocol remains a separate layer from the I2SPI selection frame.

The Master Router S3 hosts I2C selection and SPI data and provides the supervisory timebase. The C5 handles network/UI work. SPI-slave transaction readiness is specified as a local S3-to-selector READY trace and a two-bit extension in the existing I2SPI identity status byte; the RJ45 conductor map is unchanged. The exact S3 GPIO remains unassigned pending identification and continuity checks for the actual SuperMini board. Each hub continues its local control loop without the router. Commands must be bounded, sequenced and protected by finite leases; stale or lost router traffic must not leave an unbounded remote setpoint active.

I2SPI `CS_STROBE` frames SPI chip-select transactions; it is **not** a global fan synchronization edge. Precision cross-hub phase alignment must first be evaluated using timestamp exchange and scheduled application. If the measured uncertainty is too large, add a dedicated FAN_SYNC conductor or a reviewed harness revision; do not repurpose CS_STROBE. The standard eight-conductor I2SPI cable already allocates its conductors to power/ground, SPI, CS_STROBE and I2C.

The protocol's theoretical node/channel address count is not a throughput guarantee. Practical scale is bounded by selection and SPI transaction time, cable capacitance/signal integrity, node population, power distribution and host/hub CPU capacity. The first meaningful scale-out result is two real or faithfully emulated hubs with measured traffic and fault behavior.

## CI and verification gates

- Strict native C11 timing, controller, fan-hub protocol codec and portable endpoint-dispatch tests with warnings as errors.
- ESP-IDF 5.5.6 ESP32-S3 build.
- qemu_esp32 boot smoke with outputs disabled. The current QEMU S3 model does not certify LEDC waveform behavior or real electrical tach input.
- QEMU selector READY status transitions now have a fan-hub qtest. Add the ESP32-S3 SPI-slave one-slot queue, request/poll exchange, endpoint/lease model and qtests before treating emulator coverage as transport verification.
- Physical validation with an oscilloscope/logic analyzer, independent tachometer, current/power measurement and acoustic capture.
- No claimed sub-50-µs cross-hub lock, stable fan startup, thermal safety, or dB reduction until measured on the target hardware.

## Deferred work

Physical carrier and fan characterization, merge and bench validation of the ATtiny412 fan-hub selector PR, selection of a continuity-verified SuperMini READY GPIO, ESP-IDF fan-hub SPI-slave adapter, Router capability check and I2SPI host, full fan-hub QEMU SPI endpoint/request-poll/lease model, Core 0-to-Core 1 mailbox integration, clock discipline/FAN_SYNC, Master Router C5+S3, USB command protocol, NVS curves, TMP102/NTC acquisition, standalone thermal curve, optional ESP-NOW, Ethernet/PoE, independent hardware fault cutoff, acoustic measurements and 8-port/64-fan scaling remain open. The V1 source/build/boot gate does not close any of those hardware or multi-hub gates.
