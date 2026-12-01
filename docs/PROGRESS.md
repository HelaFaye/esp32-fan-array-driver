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

The optional remote-module integration work added READY selector coverage across repositories; it is not a dependency of the direct-wired four-port hub. CI run [#61](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46561881376) on `c87f6e2c` — **success**: both `native-timing` and `firmware-qemu` passed. The native job compiled all four strict suites; the firmware job built qemu_esp32, compiled the ESP-IDF 5.5.6 S3 firmware and passed the outputs-disabled boot smoke.

Optional I2SPI selector qtest evidence: QEMU run [#71](https://github.com/HelaFaye/qemu_esp32/actions/runs/46562859665) — **success**, including `fan-hub-ready`; Firmware-in-QEMU run [#95](https://github.com/HelaFaye/qemu_esp32/actions/runs/46562859654) passed its existing regression suite. These tests prove the selector model, not the S3 transaction queue or fan-control electronics.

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
| I2SPI selector/host | Optional remote-module expansion; not required for direct-wired V1 | Existing SlimeVR selection firmware is reusable; optional `FAN_HUB_SELECTOR` draft PR #5 adds READY status for a remote SPI endpoint. Router host and physical validation remain open |
| Hub clock discipline / dedicated FAN_SYNC | Not implemented | CS_STROBE is SPI transaction framing, not a fan synchronization edge |
| USB host command protocol, NVS curves and temperature sensors | Not implemented | Standalone curve/failover path remains future work |
| Master Router S3+C5 and multi-hub fabric | Architecture only | Two-hub chain, S3↔C5 link, throughput and timing remain untested |
| Ethernet / PoE | Deferred architecture | No Ethernet or PoE driver; I2SPI is an optional remote-module transport |

## Optional I2SPI expansion path

I2SPI is an **optional wired expansion fabric** for remote SPI-capable fan-controller modules. The baseline four-port hub connects its fans directly to the ESP32-S3 carrier and needs no ATtiny selector.

- A selected SPI target represents a remote fan-controller module (which may manage several locally wired fans), not an individual bare PWM fan.
- The I2SPI selector plane uses I2C; SPI carries the selected module's application frames. Selector frames and fan-control application frames are separate protocols.
- The existing external ATtiny412 selector and hardware CS gate are reusable only if this remote-module fabric is chosen. The draft `FAN_HUB_SELECTOR` build repurposes PA3 as a local READY input; status bit 4 reports transaction-ready and bit 5 advertises support. The exact READY GPIO remains unassigned pending board identification and continuity checks.
- If adopted, the Master Router ESP32-S3 is the I2SPI I2C-master/SPI-host and supervisory timebase; the proposed ESP32-C5 handles 5 GHz Wi-Fi 6, UI and network services.
- Each remote module retains its local control and safety policy. Router commands are bounded and protected by finite leases; loss of the router or bus must not stop local fan control.
- SPI traffic carries bounded target/profile commands, leases, clock metadata and lower-rate telemetry. It does not carry raw tach transitions or per-millisecond PWM updates.
- I2SPI `CS_STROBE` is transaction framing, not a global fan-sync edge. A separate FAN_SYNC conductor is conditional on timing measurements.
- Address-space ceilings are not practical throughput guarantees. Measure bus occupancy, cable behavior, power and CPU headroom before scaling.

The optional remote-controller SPI application protocol draft is in `docs/FAN_HUB_SPI_PROTOCOL.md`; the optional I2SPI integration notes are in `docs/I2SPI_INTEGRATION.md`.

## Optional remote-module response-readiness work

The optional selector-side firmware and emulator work has moved from design-only to executable drafts. It is not a dependency of the directly wired four-port V1 hub:

- [SlimeVR-Tracker-ESP draft PR #5](https://github.com/HelaFaye/SlimeVR-Tracker-ESP/pull/5) adds `FAN_HUB_SELECTOR` for this optional endpoint. Commit `0f31b329` fixes the executable mode of the AVR compile check and the new protocol comment formatting. PR state/CI is tracked in that repository; this feature is not needed for direct fan wiring.
- [qemu_esp32 patch 0031](https://github.com/HelaFaye/qemu_esp32/commit/dcb8ace2f4d570879ee8cf1c91d59affb2797a5c) models fan-hub nodes as locally powered, exposes a per-node READY GPIO and samples status bits 4/5 in I2SPI identity. QEMU patch CI [#71](https://github.com/HelaFaye/qemu_esp32/actions/runs/46562859665) passed the build and all QTests.
- The QEMU test drives READY directly. It does not yet model the ESP-IDF queue or the V1 64-byte request/response-poll endpoint.


The response-readiness topology is specified for a future remote SPI-controller module (design only; not required for direct-wired V1):

- If a remote SPI-module network is selected, keep the I2SPI v3 external ATtiny412 selector per remote SPI target and preserve `CS = CS_STROBE OR ARMED_N`. This is not a required component of a local four-port hub.
- For that optional remote-module target, add one local 3.3 V `SPI_READY` trace from its S3 to ATtiny412 PA3 (physical pin 7). PA3 is normally `PinSensorPower`; the selector variant must remove that sensor-rail function and must not carry the generic pass-FET circuit.
- Extend the four-byte I2SPI identity status for this fan-hub selector variant: bit 4 = `SPI_TRANSACTION_READY`; bit 5 = `SPI_READY_SUPPORTED`. The selector samples PA3 in its I2C read callback. Old/general selector nodes do not advertise the capability, and the Router must fail closed rather than assume a fixed delay.
- READY is asserted only after one complete 64-byte SPI-slave transaction descriptor has been accepted by the ESP-IDF queue. It is lowered in the bounded completion path; the Core 0 transport task prepares and queues the next request or response descriptor, then asserts READY again. The Router serializes one outstanding request and checks the identity status before each transaction.
- The S3 GPIO number, pull-down value and carrier trace are not assigned until the exact SuperMini board revision and exposed-pad continuity are confirmed. No hardware or SPI-transport validation is claimed.

Optional cross-repository follow-up, only if remote SPI-controller modules are selected: finish the `SlimeVR-Tracker-ESP` selector variant, extend the `qemu_esp32` endpoint model/qtests, then implement the ESP-IDF SPI-slave adapter and verify the one-slot queue/ISR handoff.

## CI evidence and limits

CI run [46551273021](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46551273021) passed on commit `811804c2` after keeping the portable codec out of the unused ESP-IDF component graph. It passed native timing, controller, codec, ESP-IDF 5.5.6 build and QEMU boot. Earlier baseline run [46540801591](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46540801591) also passed before protocol changes.

1. Native timing and controller tests passed.
2. ESP-IDF 5.5.6 ESP32-S3 firmware build passed.
3. qemu_esp32 boot smoke passed.

The portable codec and endpoint dispatcher are compiled in separate executables with `-std=c11 -Wall -Wextra -Werror -pedantic`. Codec golden-vector/CRC/malformed-frame/padding/poll tests and endpoint HELLO/status/targets/lease/expiry/idempotency/sequence tests passed the native job in run [#57](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46552746101). Run #57 also completed its pinned qemu_esp32 build, ESP32-S3 firmware build and outputs-disabled boot smoke successfully. Runs #55 and #56 exposed, respectively, an unused helper and duplicate test `main()`; those CI integration issues were corrected in later commits.

The QEMU log confirms `app_main()` ran, printed all four phase-plan entries, and reported `FAN_HUB_READY ... outputs=disabled`. The outputs-disabled gate is intentional. This smoke proves application startup and logging in the modeled environment; it does **not** validate LEDC waveform quality, PCNT behavior with real tach edges, electrical noise immunity, fan response, thermal protection, multi-hub transport or acoustic cancellation.

No physical SuperMini/fan validation has been performed. Native software tests are not fan characterization. CI build/boot does not establish PWM waveform quality, tach electrical integrity, fan startup reliability, thermal protection, acoustic phase cancellation, cross-hub timing or safety. Software fallback duty is not an independent hardware power cutoff.

## Next implementation sequence

1. **Complete direct-wired four-port V1 hardware.** Identify the exact SuperMini/carrier revision, verify GPIO continuity and signal conditioning, measure 25 kHz PWM, tach electrical levels, fan startup current and local controller behavior with characterized fans.
2. **Complete standalone behavior.** Implement and validate local curves, temperature inputs, fault policy and finite-lease expiry behavior before depending on any remote authority.
3. **Choose a scale-out topology from the actual fan wiring.** Prefer another direct-wired fan-control hub when that is simpler. Do not add an ATtiny selector merely because the fan count exceeds four.
4. **Only if remote SPI-controller modules are selected:** finish [SlimeVR-Tracker-ESP draft PR #5](https://github.com/HelaFaye/SlimeVR-Tracker-ESP/pull/5), implement the ESP-IDF SPI-slave transport, connect the portable dispatcher through the bounded Core 1 mailbox, and extend QEMU with the complete request/poll endpoint and lease model.
5. **If I2SPI is selected:** implement and validate the Master Router host, one-hot MISO ownership, READY capability checks, missing/malformed-node handling, lease expiry and measured telemetry budgets.
6. **Scale from measurements.** Measure utilization, command latency, clock offset/uncertainty, fault isolation and acoustic phase behavior before adding another chain or dedicated FAN_SYNC.

The detailed milestone owners and exit criteria are maintained in `docs/DEVELOPMENT_PLAN.md`.
