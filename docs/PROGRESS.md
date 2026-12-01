# Firmware project progress

_Last updated: 2026-11-30_

## Repository and verified baseline

- Repository: `HelaFaye/esp32-fan-array-driver`
- Active branch: `wip/fan-rpm-controller`
- Board target: ESP32-S3 SuperMini-based four-port V1; exact manufacturer and PCB revision are not yet recorded.
- ESP-IDF: 5.5.6; build target: `esp32s3`.
- Original baseline: `7b0a2c7851483d3512dfb6eeb600cf081651aa2b`; baseline CI [46517170344](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46517170344) passed.
- Latest firmware source change in this implementation pass: `96b5344d2fc8f645e33829d7cae779f32d60882f` (select USB Serial/JTAG console for the SuperMini/QEMU boot path).
- I2SPI architecture adoption: `cbe34474e5bdf6b935218515e2798172dcc79ec9`.
- Previous documentation alignment: `84f57f58afe8002d2021d9ec8f49066517a4977f`.
- Latest fully green baseline before protocol implementation: `7894496ffe22f908d1f3870d6e664a3743266e6c`.
- Baseline CI [46540801591](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46540801591) — **success**. Both native timing/controller tests and ESP-IDF 5.5.6 ESP32-S3 build plus qemu_esp32 boot smoke passed.
- Fan-hub SPI V1 frame/codec implementation: `75e7cebdbb0e7b7ecda2c3753b5ca4b3ae8f7cf1` (CI triggered; result pending at the time of this documentation update).
- Simulator reference: [MI50 fan-array digital twin](https://github.com/HelaFaye/mi50-duct_shroud-sim-/tree/wip/fan-array-digital-twin-architecture).

The supplied system handoff remains the governing architecture. The overall project is simulator-first; this firmware branch is an explicitly requested downstream M6 hardware-integration substage. It does not supersede simulator airflow, frequency-domain acoustics, thermal modeling or browser work.

## V1 architecture and implementation

The first scaffold included an MCPWM-based output/capture experiment. That was not the peripheral architecture specified for V1. The active four-port application path is now **LEDC + PCNT + GPIO timestamp ISR**:

- Four LEDC low-speed timers/channels, one per fan, configured for 25 kHz and 10-bit duty.
- Four PCNT units, one per fan, counting falling tach edges with a 1,000 ns default hardware glitch filter.
- GPIO negative-edge ISR timestamps accepted tach transitions using the local microsecond timer.
- The timestamp ISR has a separate 2,000 µs minimum-edge interval by default (the original handoff's 15,000 RPM guard at 2 PPR).
- Edge indices advance even if the bounded timestamp queue drops a record, allowing RPM estimation to account for missing timestamp records.
- The real-time fan task is pinned to Core 1 and requests a 1 kHz update interval.
- The native console uses the ESP32-S3 USB Serial/JTAG peripheral rather than USB CDC/OTG. This matches the SuperMini native USB data path and the serial peripheral modeled by qemu_esp32.
- Core 0 is reserved for the planned fan-hub SPI-slave protocol, I2SPI lease/clock handling, USB host commands and local curve/sensor housekeeping.
- The portable controller includes per-fan speed PI, startup delay/boost, two-interval stable-RPM qualification and hold timing, optional mechanical phase correction, anti-windup, duty slew, tach timeout/recovery and a control-task watchdog.
- Phase correction defaults disabled and requires characterized phase gain. The target phase is constrained to the half-blade-pitch range for the configured blade count. Positive phase error denotes a late/lagging tach edge and increases speed request; negative denotes early/leading and decreases it. Native regression tests cover both directions.
- Kconfig output/control gates default off. Missing tuning values do not fall back to arbitrary runtime constants.

The prior MCPWM capture/PWM implementation is not used by the V1 application. Its earlier commits remain in branch history; the current application links the LEDC/PCNT path.

## Current V1 implementation status

| Work item | Status | Evidence / boundary |
|---|---|---|
| Portable fixed-point controller | Implemented | Strict native timing/controller tests passed in CI run `46539803469` |
| RPM from edge-index/timestamp delta | Implemented | Native tests include queue-drop index gaps and duplicate/stale observations |
| Startup/stagger qualification and recovery | Implemented | Native tests cover delayed start, stable intervals plus hold, timeout and recovery |
| Mechanical phase error/wrap term | Implemented, opt-in | Native tests cover modulo behavior, 7-blade half-pitch bound and lead/lag correction direction; gain is not physically tuned |
| LEDC 4× 25 kHz / 10-bit adapter | Implemented in source | ESP-IDF 5.5.6 build passed; QEMU does not model output waveform |
| PCNT 4× falling-edge counters | Implemented in source | ESP-IDF build passed; physical tach/filter behavior unmeasured |
| GPIO timestamp ISR + 2 ms software edge guard | Implemented in source | ESP-IDF build passed; electrical noise behavior unmeasured |
| Core 1 control task / Core 0 reservation | Integrated | Firmware build passed; no inter-core transport endpoint yet |
| USB Serial/JTAG application console | Integrated | QEMU boot smoke now captures the application log |
| SuperMini GPIO carrier profile | Proposed only | GPIO4–7 PWM and GPIO8–11 tach; exact board revision and continuity not verified |
| 12 V carrier, PD, buffers and per-port protection | Not implemented | Hardware/BOM/electrical review required |
| Fan-hub SPI application protocol | V1 frame envelope frozen; opcode-specific payload schemas remain to be frozen | 64-byte frame, two-phase request/read turnaround, CRC-16/CCITT-FALSE, opcodes/statuses and sequence rules documented; portable codec and golden-vector tests added |
| Fan-hub SPI-slave endpoint | Not implemented | Portable codec exists; no Core 0 SPI-slave endpoint, response-buffer handoff or lease/sequence state machine yet |
| I2SPI selector/host | Architecture adopted; not implemented | I2SPI v3 selection is documented; selector nodes, host/target drivers and one-hub test remain open |
| Hub clock discipline / dedicated FAN_SYNC | Not implemented | CS_STROBE is SPI transaction framing, not a fan synchronization edge |
| USB host command protocol, NVS curves and temperature sensors | Not implemented | Standalone curve/failover path remains future work |
| Master Router S3+C5 and multi-hub fabric | Architecture only | Two-hub chain, S3↔C5 link, throughput and timing remain untested |
| Ethernet / PoE | Deferred architecture | No Ethernet or PoE driver; I2SPI is the selected wired expansion path |

## I2SPI architecture decision

I2SPI v3 is the **primary wired expansion path** for larger fan arrays. ESP-NOW is optional for installations where a wired harness is not practical.

- One selected SPI target represents one four-port fan hub, not one target per fan/PWM output.
- The I2SPI selector plane uses I2C; SPI carries the selected hub's application frames. Selector frames and fan-hub application frames are separate protocols.
- The reference topology uses an external selector node to gate each hub's active-low SPI chip-select. The first prototype follows the reference one-channel selector-node approach.
- The Master Router ESP32-S3 is the I2SPI I2C-master/SPI-host and supervisory timebase. The proposed ESP32-C5 handles 5 GHz Wi-Fi 6, UI and network services.
- Each hub retains its local 1 kHz control and safety policy. Router commands are bounded and protected by finite leases; the hub must remain safe and autonomous if the router or bus disappears.
- SPI traffic carries target/profile commands, leases, clock metadata and lower-rate telemetry. It does not carry raw tach transitions or per-millisecond PWM updates.
- I2SPI `CS_STROBE` is transaction framing, not a global fan-sync edge. First evaluate timestamp exchange and scheduled apply; add a separate FAN_SYNC conductor only if measured timing uncertainty requires it.
- Reference address-space ceilings are not practical throughput guarantees. Bus occupancy, selector timing, cable capacitance/signal integrity, node population, power and CPU headroom must be measured.
- First scale-out acceptance target is two four-port hubs on one chain (eight fans), not a theoretical 64-channel configuration.

The fan-hub SPI application protocol draft is in `docs/FAN_HUB_SPI_PROTOCOL.md`; the I2SPI integration notes are in `docs/I2SPI_INTEGRATION.md`.

## CI evidence and limits

CI run [46540801591](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46540801591) passed on branch head `7894496` before the protocol-codec change:

1. Native timing and controller tests passed.
2. ESP-IDF 5.5.6 ESP32-S3 firmware build passed.
3. qemu_esp32 boot smoke passed.

The new protocol codec is compiled locally with `-std=c11 -Wall -Wextra -Werror -pedantic`; golden-vector round-trip, CRC, malformed-frame, reserved-field, payload-boundary and zero-poll tests pass. The CI workflow now includes the same strict native codec build; its first run for commit `75e7ceb` is pending.

The QEMU log confirms `app_main()` ran, printed all four phase-plan entries, and reported `FAN_HUB_READY ... outputs=disabled`. The outputs-disabled gate is intentional. This smoke proves application startup and logging in the modeled environment; it does **not** validate LEDC waveform quality, PCNT behavior with real tach edges, electrical noise immunity, fan response, thermal protection, multi-hub transport or acoustic cancellation.

No physical SuperMini/fan validation has been performed. Native software tests are not fan characterization. CI build/boot does not establish PWM waveform quality, tach electrical integrity, fan startup reliability, thermal protection, acoustic phase cancellation, cross-hub timing or safety. Software fallback duty is not an independent hardware power cutoff.

## Next implementation sequence

1. **Complete opcode payload schemas and endpoint semantics.** The V1 envelope is frozen: fixed 64-byte frames, 12-byte header, up to 50 payload bytes, CRC-16/CCITT-FALSE, little-endian fields and explicit request-then-zero-poll response turnaround. The portable codec and native golden-vector tests are implemented; confirm their CI run.
2. **Implement the hub SPI-slave endpoint on Core 0.** Keep command validation and application bounded; preserve the Core 1 real-time loop. Add endpoint tests and a fan-hub-specific QEMU model/qtests rather than treating the existing ICM45686 I2SPI model as a fan endpoint.
3. **Bring up the local four-port hardware path.** Identify the exact SuperMini/carrier revision, verify GPIO continuity and signal conditioning, measure 25 kHz PWM, tach electrical levels, fan startup current and local controller behavior with four characterized identical fans.
4. **Implement Master Router S3 I2SPI host and selector control.** Validate one selector node and one fan hub before adding more targets. Test one-hot MISO ownership, missing/malformed nodes, lease expiry and telemetry budgets.
5. **Add standalone operation.** Implement NVS-backed local curves, temperature inputs and finite-lease expiry behavior before relying on router connectivity.
6. **Integrate two hubs on one chain and then the S3+C5 router.** Measure transaction utilization, command latency, clock offset/uncertainty, fault isolation and acoustic phase behavior.
7. **Scale only from measurements.** Add FAN_SYNC if software time discipline cannot meet the measured phase budget. Test a second chain before approaching 64 channels.

The detailed milestone owners and exit criteria are maintained in `docs/DEVELOPMENT_PLAN.md`.
