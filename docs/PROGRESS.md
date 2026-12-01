# Firmware project progress

_Last updated: 2026-11-30 (America/Los_Angeles)_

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
- Fan-hub SPI V1 frame/codec implementation: `75e7cebdbb0e7b7ecda2c3753b5ca4b3ae8f7cf1`; full codec/native + ESP-IDF/QEMU CI passed in run [#54](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46551273021).
- Latest endpoint-dispatch work: `12892afb6389c5c38b5d40cc1a86d1592c9f12c2`; strict unused-helper correction `973b0d07a8c9b7dcb26e5ea546816c3f01ba7544`; CI job separation `d49019c429d66adb84770c505f7ce36e0194647b`; capability-advertisement hardening and payload/readiness documentation `a5061814dee504121fdfdf2ae0b3f17116cea691`; plan/progress alignment `778a2316c46b06bc4d04d27d85c1628da9431158`.
- V1 response-readiness decision and cross-repository integration plan: `c87f6e2c71ddd361d97f225546e5e29c5a536807`.
- CI run [#57](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46552746101) — **success**: native timing, RPM-controller, codec and portable endpoint suites passed; pinned qemu_esp32 built, ESP32-S3 firmware compiled, and the existing outputs-disabled firmware boot smoke passed.
- CI run [#58](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46553086779) on `a5061814` — **success**: native suites and ESP-IDF/QEMU firmware build plus boot smoke passed.
- CI run [#59](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46553273534) on `778a2316` — **success**: native suites and ESP-IDF/QEMU firmware build plus boot smoke passed.
- CI run [#60](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46553398963) on `8b28c3c9` — **success**: both native and firmware/QEMU jobs passed; strict endpoint tests, ESP-IDF 5.5.6 build and outputs-disabled QEMU boot smoke completed.

The next documentation and integration gate is fan-hub READY selector coverage across repositories. CI run [#61](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46561881376) on `c87f6e2c` — **success**: both `native-timing` and `firmware-qemu` passed. The native job compiled all four strict suites; the firmware job built qemu_esp32, compiled the ESP-IDF 5.5.6 S3 firmware and passed the outputs-disabled boot smoke.

QEMU fan-hub selector qtest evidence: run [#71](https://github.com/HelaFaye/qemu_esp32/actions/runs/46562859665) — **success**, including the new `fan-hub-ready` case; QEMU Firmware-in-QEMU run [#95](https://github.com/HelaFaye/qemu_esp32/actions/runs/46562859654) also passed its existing regression suite. These tests prove the selector model, not the S3 transaction queue.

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
| Fan-hub SPI application protocol | V1 frame envelope and first implemented payload schemas documented | 64-byte frame, two-phase request/read turnaround, CRC-16/CCITT-FALSE, HELLO/GET_STATUS/SET_TARGETS/SET_LEASE/TIME_EXCHANGE layouts, capabilities and status rules; codec CI passed run #54 |
| Portable fan-hub SPI endpoint dispatcher | Implemented; strict native CI passed run #57 | Bounded target validation, atomic four-channel update, finite lease, standalone fallback, duplicate response caching, conflict/stale sequence rejection and telemetry encoding; it returns effects, not direct controller calls |
| ESP32-S3 SPI-slave transport | Not implemented; V1 one-slot queue/READY contract specified | No ESP-IDF SPI-slave queue/response buffer or Core 0 transport task; full QEMU queue/request-poll model remains open |
| I2SPI selector/host | Selector firmware profile in draft PR #5; Router host not implemented | External ATtiny412 selector retained; `FAN_HUB_SELECTOR` repurposes PA3 for live READY; draft PR includes status bits 4/5 and AVR compile-matrix cases; Router capability check, SuperMini GPIO selection and physical validation remain open |
| Hub clock discipline / dedicated FAN_SYNC | Not implemented | CS_STROBE is SPI transaction framing, not a fan synchronization edge |
| USB host command protocol, NVS curves and temperature sensors | Not implemented | Standalone curve/failover path remains future work |
| Master Router S3+C5 and multi-hub fabric | Architecture only | Two-hub chain, S3↔C5 link, throughput and timing remain untested |
| Ethernet / PoE | Deferred architecture | No Ethernet or PoE driver; I2SPI is the selected wired expansion path |

## I2SPI architecture decision

I2SPI v3 is the **primary wired expansion path** for larger fan arrays. ESP-NOW is optional for installations where a wired harness is not practical.

- One selected SPI target represents one four-port fan hub, not one target per fan/PWM output.
- The I2SPI selector plane uses I2C; SPI carries the selected hub's application frames. Selector frames and fan-hub application frames are separate protocols.
- The V1 topology retains an external ATtiny412 selector node and its hardware CS gate. A fan-hub-specific selector build repurposes PA3 (generic-node sensor-power gate) as a local S3 READY input; identity status bit 4 reports transaction-ready and bit 5 advertises support. One local PCB trace is added; no I2SPI cable conductor is added. The exact SuperMini GPIO driving READY remains unassigned pending board identification and continuity checks.
- The Master Router ESP32-S3 is the I2SPI I2C-master/SPI-host and supervisory timebase. The proposed ESP32-C5 handles 5 GHz Wi-Fi 6, UI and network services.
- Each hub retains its local 1 kHz control and safety policy. Router commands are bounded and protected by finite leases; the hub must remain safe and autonomous if the router or bus disappears.
- SPI traffic carries target/profile commands, leases, clock metadata and lower-rate telemetry. It does not carry raw tach transitions or per-millisecond PWM updates.
- I2SPI `CS_STROBE` is transaction framing, not a global fan-sync edge. First evaluate timestamp exchange and scheduled apply; add a separate FAN_SYNC conductor only if measured timing uncertainty requires it.
- Reference address-space ceilings are not practical throughput guarantees. Bus occupancy, selector timing, cable capacitance/signal integrity, node population, power and CPU headroom must be measured.
- First scale-out acceptance target is two four-port hubs on one chain (eight fans), not a theoretical 64-channel configuration.

The fan-hub SPI application protocol draft is in `docs/FAN_HUB_SPI_PROTOCOL.md`; the I2SPI integration notes are in `docs/I2SPI_INTEGRATION.md`.

## M6.5 response-readiness decision

The selector-side firmware and emulator work has now moved from design-only to executable drafts:

- [SlimeVR-Tracker-ESP draft PR #5](https://github.com/HelaFaye/SlimeVR-Tracker-ESP/pull/5) adds `FAN_HUB_SELECTOR`; commit `0f31b329` fixes the executable mode of the AVR compile check and the new protocol comment formatting. Its post-fix PR CI run #19 is pending/in progress as of this update.
- [qemu_esp32 patch 0031](https://github.com/HelaFaye/qemu_esp32/commit/dcb8ace2f4d570879ee8cf1c91d59affb2797a5c) models fan-hub nodes as locally powered, exposes a per-node READY GPIO and samples status bits 4/5 in I2SPI identity. QEMU patch CI [#71](https://github.com/HelaFaye/qemu_esp32/actions/runs/46562859665) passed the build and all QTests.
- The QEMU test drives READY directly. It does not yet model the ESP-IDF queue or the V1 64-byte request/response-poll endpoint.


The V1 response-readiness topology is now specified (design decision; not yet implemented):

- Keep the I2SPI v3 external ATtiny412 selector per fan hub and preserve the hardware equation `CS = CS_STROBE OR ARMED_N`. The integrated-S3 I2C-slave-selector candidate is not selected for the first hardware revision.
- Add one local 3.3 V `SPI_READY` trace from the hub S3 to ATtiny412 PA3 (physical pin 7). PA3 is currently `PinSensorPower` in the generic sensor-node firmware; the fan-hub selector variant must remove that sensor-rail function and must not carry the generic pass-FET circuit.
- Extend the four-byte I2SPI identity status for this fan-hub selector variant: bit 4 = `SPI_TRANSACTION_READY`; bit 5 = `SPI_READY_SUPPORTED`. The selector samples PA3 in its I2C read callback. Old/general selector nodes do not advertise the capability, and the Router must fail closed rather than assume a fixed delay.
- READY is asserted only after one complete 64-byte SPI-slave transaction descriptor has been accepted by the ESP-IDF queue. It is lowered in the bounded completion path; the Core 0 transport task prepares and queues the next request or response descriptor, then asserts READY again. The Router serializes one outstanding request and checks the identity status before each transaction.
- The S3 GPIO number, pull-down value and carrier trace are not assigned until the exact SuperMini board revision and exposed-pad continuity are confirmed. No hardware or SPI-transport validation is claimed.

Required cross-repository follow-up: update the fan-hub selector variant in `SlimeVR-Tracker-ESP`, extend the `qemu_esp32` I2SPI model/qtests for the status bits and readiness transitions, then implement the ESP-IDF driver and verify the one-slot queue/ISR handoff.

## CI evidence and limits

CI run [46551273021](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46551273021) passed on commit `811804c2` after keeping the portable codec out of the unused ESP-IDF component graph. It passed native timing, controller, codec, ESP-IDF 5.5.6 build and QEMU boot. Earlier baseline run [46540801591](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46540801591) also passed before protocol changes.

1. Native timing and controller tests passed.
2. ESP-IDF 5.5.6 ESP32-S3 firmware build passed.
3. qemu_esp32 boot smoke passed.

The portable codec and endpoint dispatcher are compiled in separate executables with `-std=c11 -Wall -Wextra -Werror -pedantic`. Codec golden-vector/CRC/malformed-frame/padding/poll tests and endpoint HELLO/status/targets/lease/expiry/idempotency/sequence tests passed the native job in run [#57](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46552746101). Run #57 also completed its pinned qemu_esp32 build, ESP32-S3 firmware build and outputs-disabled boot smoke successfully. Runs #55 and #56 exposed, respectively, an unused helper and duplicate test `main()`; those CI integration issues were corrected in later commits.

The QEMU log confirms `app_main()` ran, printed all four phase-plan entries, and reported `FAN_HUB_READY ... outputs=disabled`. The outputs-disabled gate is intentional. This smoke proves application startup and logging in the modeled environment; it does **not** validate LEDC waveform quality, PCNT behavior with real tach edges, electrical noise immunity, fan response, thermal protection, multi-hub transport or acoustic cancellation.

No physical SuperMini/fan validation has been performed. Native software tests are not fan characterization. CI build/boot does not establish PWM waveform quality, tach electrical integrity, fan startup reliability, thermal protection, acoustic phase cancellation, cross-hub timing or safety. Software fallback duty is not an independent hardware power cutoff.

## Next implementation sequence

1. **Finish and merge the fan-hub selector READY profile.** The ATtiny412 `FAN_HUB_SELECTOR` implementation is in [draft PR #5](https://github.com/HelaFaye/SlimeVR-Tracker-ESP/pull/5); complete post-fix CI, preserve the script executable bit, then review/merge. Keep the actual S3 GPIO unassigned until the exact SuperMini revision and carrier continuity are verified.
2. **Implement the ESP-IDF SPI-slave transport on Core 0.** Use a one-slot queued transaction, a bounded completion callback and a single owner task. Lower READY on completion; raise it only after the next complete request/response descriptor is queued. Keep all endpoint work off Core 1.
3. **Connect the portable dispatcher to a Core 1 mailbox.** Publish complete latest target snapshots; Core 1 alone calls `fan_controller_set_target()`. Ensure lease expiry restores the local target through the same mailbox even with no SPI traffic.
4. **Extend the fan-hub QEMU model beyond selector READY.** The selector status/GPIO test has passed in QEMU run #71. Add the ESP32-S3 one-slot SPI-slave queue and full request/poll endpoint model, then test matching responses, duplicate requests, malformed frames and lease expiry; the existing ICM45686 target remains only a selector/CS stand-in, not a fan endpoint.
5. **Bring up the local four-port hardware path.** Identify the exact SuperMini/carrier revision, verify GPIO continuity and signal conditioning, measure 25 kHz PWM, tach electrical levels, fan startup current and local controller behavior with four characterized identical fans.
6. **Implement Master Router S3 I2SPI host and selector control.** Validate one selector node and one fan hub before adding more targets. Test one-hot MISO ownership, missing/malformed nodes, lease expiry and telemetry budgets.
7. **Add standalone operation.** Implement NVS-backed local curves, temperature inputs and finite-lease expiry behavior before relying on router connectivity.
8. **Integrate two hubs on one chain and then the S3+C5 router.** Measure transaction utilization, command latency, clock offset/uncertainty, fault isolation and acoustic phase behavior.
9. **Scale only from measurements.** Add FAN_SYNC if software time discipline cannot meet the measured phase budget. Test a second chain before approaching 64 channels.

The detailed milestone owners and exit criteria are maintained in `docs/DEVELOPMENT_PLAN.md`.
