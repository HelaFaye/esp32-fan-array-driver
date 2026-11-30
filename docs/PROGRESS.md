# Firmware project progress

_Last updated: 2026-11-30_

## Baseline and governing direction

- Repository: `HelaFaye/esp32-fan-array-driver`
- Active branch: `wip/fan-rpm-controller`
- Reference board: ESP32-S3 SuperMini-based four-port V1; exact clone/revision is not yet recorded.
- ESP-IDF: 5.5.6; build target `esp32s3`.
- Original baseline: `7b0a2c7851483d3512dfb6eeb600cf081651aa2b`; baseline CI [46517170344](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46517170344) passed.
- Latest firmware source commit: `96b5344d2fc8f645e33829d7cae779f32d60882f` (USB Serial/JTAG console selection for SuperMini/QEMU).
- I2SPI architecture adoption commit: `cbe34474e5bdf6b935218515e2798172dcc79ec9`.
- Current documentation sync commit before this update: `84f57f58afe8002d2021d9ec8f49066517a4977f`.
- Latest full CI run: [46538920761](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46538920761) — **passed** on source commit `96b5344`. Native timing/controller tests, ESP-IDF 5.5.6 firmware build and qemu_esp32 boot smoke all succeeded.
- Simulator reference: [MI50 fan-array digital twin](https://github.com/HelaFaye/mi50-duct_shroud-sim-/tree/wip/fan-array-digital-twin-architecture).

The attached original handoff remains the governing system architecture. The overall project is simulator-first; this firmware branch is an explicitly requested downstream M6 hardware-integration substage. It does not supersede simulator airflow, acoustic, thermal or browser work.

## V1 architecture pivot

The first scaffold used an optional MCPWM-based output/capture experiment. That was not the peripheral architecture in the supplied V1 plan. The active four-port V1 control path has been changed to the specified **LEDC + PCNT + GPIO timestamp ISR** design:

- Four LEDC low-speed timers/channels, one per fan, 25 kHz, 10-bit duty.
- Four PCNT units, one per fan, counting falling tach edges with a 1,000 ns default hardware glitch filter.
- Four GPIO negative-edge handlers timestamp accepted tach transitions with the local microsecond timer.
- The timestamp ISR applies a separate 2,000 µs minimum edge interval by default (the original handoff's 15,000 RPM guard at 2 PPR).
- Edge indices advance even if the bounded timestamp queue drops a record, allowing RPM estimation to account for missing timestamps.
- The real-time fan task is pinned to Core 1 and requests a 1 kHz update interval.
- The console uses the ESP32-S3 USB Serial/JTAG peripheral rather than USB CDC/OTG. This matches the SuperMini native USB data path and the serial peripheral modeled by qemu_esp32.
- Core 0 is reserved for the planned fan-hub SPI-slave protocol, USB/sensor housekeeping and local curve/lease handling.
- The portable controller includes per-fan speed PI, startup delay/boost, two-interval stable-RPM qualification and hold timing, optional mechanical phase correction, anti-windup, duty slew, tach timeout/recovery and control-task watchdog.
- Phase correction defaults disabled and requires a characterized phase gain. The code constrains the target phase to the half-blade-pitch range for the configured blade count. Positive phase error denotes a late/lagging tach edge and increases speed request; negative denotes early/leading and decreases it. A native regression test covers both directions.
- Kconfig output/control gates default off. Missing tuning values do not fall back to arbitrary runtime constants.

The previous MCPWM capture/PWM implementation is not used by the V1 application. Its earlier commits remain in branch history; the current root/main build links the LEDC/PCNT path.

## Current V1 implementation status

| Work item | Status | Evidence / boundary |
|---|---|---|
| Portable fixed-point controller | Implemented | Strict native timing/controller tests passed in CI run `46538920761` on commit `96b5344` |
| RPM from edge-index/timestamp delta | Implemented | Native tests include queue-drop index gaps and duplicate/stale observations |
| Mechanical phase error/wrap term | Implemented, opt-in | Native tests cover 7-blade half-pitch bound, modulo behavior and lead/lag correction direction; gain not physically tuned |
| LEDC 4× 25 kHz / 10-bit adapter | Implemented in source | ESP-IDF 5.5.6 build passed; QEMU does not model output waveform |
| PCNT 4× falling-edge counters | Implemented in source | ESP-IDF 5.5.6 build passed; physical tach/filter behavior unmeasured |
| GPIO timestamp ISR + 2 ms software edge guard | Implemented in source | ESP-IDF 5.5.6 build passed; electrical noise behavior not measured |
| Core 1 GPIO ISR + 1 kHz control task | Integrated | Firmware build passed; QEMU smoke boots with controller outputs intentionally disabled |
| SuperMini GPIO carrier profile | Proposed | GPIO4–7 PWM, GPIO8–11 tach; exact board clone/continuity not verified |
| 12 V carrier, PD, buffers and per-port protection | Not implemented | Hardware/BOM/electrical review required |
| Fan-hub SPI-slave endpoint | Not implemented | Protocol draft v0.1 exists; byte-level layout and ESP-IDF SPI-slave endpoint remain future work |
| USB-C host command protocol, NVS curves and sensors | Not implemented | Standalone curve failover remains future work |
| I2SPI Master Router and multi-hub fabric | Architecture adopted; not implemented | I2SPI v3 selector plus fan-hub SPI protocol draft; selector nodes, host/target drivers and two-hub test pending |
| Ethernet / PoE | Architecture only | No Ethernet or PoE driver; I2SPI is now the selected wired expansion path |

## Full-system next milestones

1. Freeze and implement the fan-hub SPI application frame/response model, then add the Core 0 SPI-slave endpoint and portable codec tests.
2. Freeze the exact SuperMini board revision, GPIO and electrical carrier.
3. Validate four identical fans on one hub: 25 kHz PWM, 10-bit duty, two-PPR tach, startup, PI stability and fault injection.
4. Implement the fan-hub SPI application protocol and ESP32-S3 SPI-slave endpoint on Core 0.
5. Implement the Master Router S3 I2SPI I2C-selection + SPI-host path and validate one selector node / one hub.
6. Add command leases, standalone NVS curves and local TMP102/NTC temperature inputs.
7. Build the S3+C5 Master Router and validate two four-port hubs on one I2SPI chain; measure bus utilization and clock offset.
8. Add a dedicated FAN_SYNC conductor if software clock discipline does not meet the acoustic phase budget; only then scale toward 64 channels.

## Verification and safety limits

CI run `46538920761` passed the strict native test suites, ESP-IDF 5.5.6 ESP32-S3 firmware build, and qemu_esp32 boot smoke. The QEMU log confirms `app_main()` ran, printed all four phase-plan entries, and reported `FAN_HUB_READY ... outputs=disabled`. The output gate was intentionally disabled; QEMU does not model LEDC waveforms or real PCNT/tach electrical behavior.

No physical SuperMini/fan validation has been performed. Native software tests are not fan characterization. CI build/boot does not establish PWM waveform quality, tach electrical integrity, fan startup reliability, thermal protection, acoustic phase cancellation, cross-hub timing or safety. The software fallback duty is not an independent hardware cutoff.
