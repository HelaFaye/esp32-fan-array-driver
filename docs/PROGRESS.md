# Firmware project progress

_Last updated: 2026-11-30_

## Baseline and governing direction

- Repository: `HelaFaye/esp32-fan-array-driver`
- Active branch: `wip/fan-rpm-controller`
- Reference board: ESP32-S3 SuperMini-based four-port V1; exact clone/revision is not yet recorded.
- ESP-IDF: 5.5.6; build target `esp32s3`.
- Original baseline: `7b0a2c7851483d3512dfb6eeb600cf081651aa2b`; its baseline CI [46517170344](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46517170344) passed.
- Current implementation commit before this documentation update: `255ae696c1201b94b20aae9613e11d8a4916887d`.
- Current commit CI: [46535753248](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46535753248). Native timing/controller job passed; ESP-IDF/QEMU job was still running at the time of this record.
- Simulator reference: [MI50 fan-array digital twin](https://github.com/HelaFaye/mi50-duct_shroud-sim-/tree/wip/fan-array-digital-twin-architecture).

The attached original handoff remains the governing system architecture. The overall project is simulator-first; this firmware branch is an explicitly requested downstream M6 hardware-integration substage. It does not supersede simulator airflow, acoustic, thermal or browser priorities.

## V1 architecture pivot

The first scaffold used an optional MCPWM-based output/capture experiment. That was not the peripheral architecture in the supplied V1 plan. The active four-port V1 control path has now been changed to the specified **LEDC + PCNT + GPIO timestamp ISR** design:

- Four LEDC low-speed timers/channels, one per fan, 25 kHz, 10-bit duty.
- Four PCNT units, one per fan, counting falling tach edges with a 1,000 ns default glitch filter.
- Four GPIO negative-edge handlers timestamp tach transitions with the local microsecond timer.
- Edge indices advance in the ISR even if the queue drops a record, allowing the RPM calculation to account for missing timestamps.
- The real-time fan task is pinned to Core 1 and requests a 1 kHz update interval.
- Core 0 is reserved for planned ESP-NOW/clock/USB/sensor protocol work.
- The portable controller includes per-fan speed PI, startup delay/boost/qualification, optional mechanical phase correction, anti-windup, duty slew, tach timeout/recovery and update-gap watchdog.
- Phase correction defaults disabled and requires a characterized phase gain. The code constrains the target phase to the half-blade-pitch range for the configured blade count.
- Kconfig output/control gates default off. Missing tuning values do not fall back to arbitrary runtime constants.

The previous MCPWM capture/PWM implementation is not used by the V1 application. Its earlier commits remain in branch history; the current root/main build links the LEDC/PCNT path.

## Current V1 implementation status

| Work item | Status | Evidence / boundary |
|---|---|---|
| Portable fixed-point controller | Implemented | Native C tests on the current integrated commit passed |
| RPM from edge-index/timestamp delta | Implemented | Native tests include dropped queue records and duplicate/stale observations |
| Mechanical phase error/wrap term | Implemented, opt-in | Native tests cover 7-blade half-pitch bound and modulo behavior; gain not physically tuned |
| LEDC 4× 25 kHz / 10-bit adapter | Implemented | ESP-IDF build validation pending; QEMU does not model LEDC output waveform |
| PCNT 4× falling-edge counters | Implemented | ESP-IDF build validation pending; physical 1,000 ns filter behavior not measured |
| Core 1 GPIO timestamp ISR + 1 kHz control task | Integrated | ESP-IDF/QEMU job pending at this record |
| SuperMini GPIO carrier profile | Proposed | GPIO4–7 PWM, GPIO8–11 tach; exact board clone/continuity not verified |
| 12 V carrier, PD, buffers and per-port protection | Not implemented | Hardware/BOM/electrical review required |
| Core 0 ESP-NOW and clock PLL | Not implemented | Full handoff protocol remains future work |
| USB-C host command protocol, NVS curves and sensors | Not implemented | Standalone curve failover remains future work |
| C5+S3 Master Router and 64-fan orchestration | Not implemented | Two four-port hubs are the first scale test |
| I2SPI / Ethernet / PoE | Architecture only | No hub transport, Ethernet or PoE driver |

## Full-system next milestones

1. Finish firmware CI and resolve build/boot failures.
2. Freeze the exact SuperMini board revision, GPIO and electrical carrier.
3. Validate four identical fans on one hub: 25 kHz PWM, 10-bit duty, 2-PPR tach, startup, PI stability and fault injection.
4. Add Core 0 ESP-NOW command/sync handling and two-step clock synchronization against a separate S3 master.
5. Add array pairing, authentication, sequence/replay protection and loss-of-master standalone behavior.
6. Add USB-C command protocol, NVS fan curves and TMP102/NTC temperature acquisition.
7. Build the S3 coordinator + C5 network/UI master and test two four-port hubs.
8. Measure cross-hub clock offset/jitter and actual blade-pass spectral changes; only then consider scaling to eight-port hubs and 64 channels.

## Verification and safety limits

No physical SuperMini/fan validation has been performed. Native software tests are not fan characterization. CI build/boot does not establish PWM waveform quality, tach electrical integrity, fan startup reliability, thermal protection, acoustic phase cancellation, cross-hub timing or safety. The software fallback duty is not an independent hardware cutoff.
