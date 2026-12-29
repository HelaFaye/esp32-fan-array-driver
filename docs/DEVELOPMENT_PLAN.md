# Firmware development plan

_Last updated: 2026-12-01_

## Governing project direction

The full MI50 cooling project remains simulator-first. Firmware is downstream M6 hardware integration and must implement the simulator/system handoff's model contracts. For the per-fan RPM controller the direction is reversed: this firmware defines the behaviour, the MI50 twin's Python and browser controllers follow it, and CI replays the twin's generated parity trace (`tests/fixtures/twin/`, SHA-256 pinned) into `fan_controller_*` (issue #7). This branch is an owner-directed firmware substage; it does not move hardware ahead of the simulator's airflow, frequency-domain acoustics, thermal modeling or browser workbench.

The firmware plan must distinguish three different kinds of evidence:
- **Implemented and CI-verified:** source, native tests, ESP-IDF compilation and emulator boot.
- **Designed but not implemented:** documented architecture/protocol work without executable transport firmware.
- **Hardware-validated:** measurements made on the actual selected board, carrier and fans. No such physical validation is claimed yet.

## Product topology

- Final target: a dual-MCU Master Router consisting of an ESP32-S3 for I2SPI host/master clock and an ESP32-C5 for 5 GHz Wi-Fi 6, UI and network services, plus modular fan hubs.
- The baseline four-port fan hub is direct-wired: all four fans connect to its local ESP32-S3 carrier through dedicated PWM and tach interfaces. No ATtiny412 selector is needed between that hub and its fans. Additional fans are added through additional fan-control capacity. I2SPI/ATtiny selection is optional infrastructure only when remote SPI-capable fan-controller modules are chosen.
- Each hub's local controller owns its 1 kHz RPM/phase loop and fault response. Bus traffic must not become a per-millisecond PWM control loop or carry raw tach edges.
- First hardware milestone: bring up one directly wired four-port hub. For more than four fans, add another locally intelligent fan controller/hub or a separately designed multi-port carrier. A two-hub I2SPI chain is an optional remote-module experiment, not a prerequisite or the default expansion method. Do not size any shared bus from theoretical address-space limits; measure utilization, cable behavior, power and CPU headroom before scaling.
- I2SPI is an optional expansion path when remote SPI-capable fan-controller modules need a shared wired selection/data bus. It is not needed for fans wired directly to their local hub. ESP-NOW is also an optional alternate for installations where a wired harness is impractical.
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
| M6.5 | Optional remote fan-module SPI endpoint and transport | Portable dispatcher + strict native tests passed; remote SPI-slave transport not implemented | Only if remote SPI-capable fan-controller modules are selected: add the SPI-slave queue/Core 0 task, Core 1 mailbox, finite lease handling and endpoint QEMU tests. Not required for the direct-wired four-port hub |
| M6.6 | Optional I2SPI selector network and host | Reference implementation available; not required for direct-wired V1 | Only implement if the chosen remote fan-controller modules use the shared I2SPI SPI-target fabric; otherwise choose a simpler inter-hub link |
| M6.7 | Hub clock discipline and optional dedicated FAN_SYNC | Not started | Timestamp exchange, offset/uncertainty bounds and future-apply scheduling; add a separate sync conductor only if measured software timing is insufficient |
| M6.8 | Standalone host, curves and temperature inputs | Not started | USB host protocol, NVS curves, TMP102/NTC acquisition and local behavior after finite I2SPI lease expiry |
| M6.9 | Optional Master Router S3+C5 and multi-hub integration | Not started | Validate S3↔C5 link and the selected inter-hub transport. Use a two-hub I2SPI chain only if remote SPI-module expansion is chosen |
| M6.10 | Cross-hub acoustic phase and array scaling | Not started | Measure phase error and acoustic result; demonstrate two-chain behavior before any expansion toward 64 channels |
| M6.11 | Optional fan-acoustic audio synthesis (MIDI and WAV-to-score) | Host-side BPF, RPM-step and fixed-carrier duty-modulation capture analysis implemented; physical characterization and playback remain open | Characterize fan BPF/safe RPM/step response; prove one note physically; implement safety-arbitrated MIDI voices; convert supported PCM WAV to fan-score events |
| M6.12 | Carrier mechanical and EMC models | Planned 2026-12-29; blocked on a committed KiCad carrier (M6.3) | FreeCAD enclosure and mounting bracket around the carrier's KiCad StepUp STEP (the hub mounts on a bracket, decided 2026-12-29), with connector, USB-C and cable clearances (FC-4); a defined fan harness (lengths, routing, shielding) and measured PWM/tach edge rise times as inputs to qemu_esp32's openEMS fan-cable coupling model (EM-2); the enclosure and board feed the antenna-near-shroud model (EM-3). Field results are derived values, not emissions or antenna measurements: bench or chamber checks confirm them. Plan: [FreeCAD and openEMS plan](https://claude.ai/artifact/NFMy12pJkrYT9z2k2mQDWd) |
| M6.X | ESP-NOW alternate transport and PoE/Ethernet carrier | Optional architecture only | Authenticated wireless fallback; or compliant Ethernet PD, isolated power and separate fan-power distribution |

## Fan-acoustic audio synthesis contract

Fan-based audio is an optional mode for the directly wired fan hub. The fans themselves are the acoustic sources; do not add a speaker/DAC as the primary output path. BPF remains the currently modeled fan-native pitch mechanism. Electrical-drive acoustics may be investigated separately, but standard four-wire PWM is a speed-command interface, not a documented audio waveform input. See [FAN_PWM_AUDIO_RESEARCH.md](FAN_PWM_AUDIO_RESEARCH.md).
\[
f_{BPF}=B\times RPM/60,\quad RPM_{target}=60f_{note}/B
\]
The calculated mapping is only a starting model; actual acoustic spectra and usable note range must be measured on the selected fan and shroud.

MIDI note events can be assigned to one fan per voice (four concurrent fundamentals on the four-port V1). Basic PCM WAV support means WAV-to-pitch/rhythm/envelope analysis and conversion into a reduced fan-score, not direct playback of audio samples. Keep the four-wire PWM carrier within the exact fan's documented range (V1 target: 25 kHz). Do not use an audible-frequency carrier or modulate the 12 V supply without explicit manufacturer approval. Fixed-carrier duty modulation at audio rates is an unvalidated experiment, not a supported feature.

The existing Core 1 task remains the sole owner of fan outputs and RPM controller state. A Core 0/host scheduler publishes bounded target snapshots to a safety arbiter. Cooling, thermal limits, faults, tach-loss response and hardware protections always override audio. Note-off returns to a safe cooling setpoint, never an automatic fan stop. Fan inertia, loudness/pitch coupling and the continuous cooling noise floor are expected limitations.

The first reference is the user-supplied 28.984 s `(gizmo-sings).wav`; its hash and first-pass dominant pitch events are recorded in [the fan audio synthesis handoff](FAN_AUDIO_SYNTHESIS_HANDOFF.md). The WAV is not stored in the repository. No physical note output has yet been demonstrated.

Host-side capture tools are available in [FAN_AUDIO_CAPTURE_TOOL.md](FAN_AUDIO_CAPTURE_TOOL.md): they analyze a microphone WAV against synchronized tach RPM, estimate RPM step response from target/measured-RPM logs, and measure microphone peaks against a synchronized fixed-carrier duty-modulation log. These tools prepare the A1 measurement workflow but do not characterize a fan without real captures. The PWM interface evidence and candidate-specific restrictions are summarized in [FAN_PWM_AUDIO_RESEARCH.md](FAN_PWM_AUDIO_RESEARCH.md). Implementation still proceeds through physical fan acoustic/RPM characterization, a single-fan note proof, MIDI scheduling, then source-WAV-to-score analysis. See [fan audio synthesis handoff](FAN_AUDIO_SYNTHESIS_HANDOFF.md) for the melody contour, safety contract and exit criteria.

## V1 real-time controller contract

- **Core 0:** owns housekeeping, USB host commands, local curves and temperature polling. If the optional remote SPI-module transport is enabled, Core 0 also owns its SPI-slave transport, request dispatcher and command leases. It publishes complete target snapshots to Core 1 through a bounded FreeRTOS mailbox; it must never mutate Core 1 controller objects directly. Optional ESP-NOW is a secondary transport.
- **Core 1:** LEDC, PCNT/tach timestamp queue and speed/phase control task, nominal 1 kHz.
- One LEDC low-speed timer/channel per fan at 25 kHz and 10-bit resolution.
- One PCNT unit per fan counting falling tach edges; 1,000 ns default hardware glitch filter plus 2,000 µs default timestamp-ISR minimum-edge guard (configurable).
- GPIO negative-edge ISR records per-edge timestamps. The controller derives RPM from edge-index delta and measured elapsed time; it must not synthesize tach samples from the 1 kHz loop.
- One controller state per fan. Initial V1 assumes a shared characterization profile for four identical fans but maintains independent target RPM, phase target and startup delay.
- Mechanical phase correction remains disabled until blade count, tach-to-blade phase relationship and phase gain are characterized. Positive phase error means late/lagging and increases the speed request; negative means early/leading and decreases it. Target offsets must respect the two-pulse/revolution ambiguity and half-pitch bound.
- Local tach, watchdog and thermal safety behavior outrank remote or acoustic commands.
- Missing board, fan or tuning data must leave outputs disabled rather than selecting generic constants that merely appear safe.

## Optional I2SPI remote-module contract

I2SPI v3 is optional infrastructure for addressing remote SPI endpoints. It is not used by the direct-wired four-port hub, and the ATtiny412 selector does not drive PWM or read fan tach signals. A remote module selected through I2SPI must itself contain the fan-control electronics and controller needed by its attached fans. The selector only gates that module's SPI chip-select. The existing selector implementation is in [SlimeVR-Tracker-ESP](https://github.com/HelaFaye/SlimeVR-Tracker-ESP); the draft [fan-hub READY selector PR #5](https://github.com/HelaFaye/SlimeVR-Tracker-ESP/pull/5) adds a local READY input for this optional SPI endpoint. The companion QEMU selector-status model/qtest is implemented in [qemu_esp32 patch commit dcb8ace](https://github.com/HelaFaye/qemu_esp32/commit/dcb8ace2f4d570879ee8cf1c91d59affb2797a5c). These components are not required to build or operate the direct-wired four-port hub.

If the optional I2SPI remote-module fabric is adopted, the Master Router S3 hosts I2C selection and SPI data and provides the supervisory timebase; the C5 handles network/UI work. SPI-slave transaction readiness uses a local remote-module S3-to-selector READY trace and status bits in the I2SPI identity byte. This is not part of the direct-wired hub's required pinout. The exact READY GPIO remains unassigned pending board identification and continuity checks. Any remote module still owns its local fan-control loop; commands must be bounded, sequenced and protected by finite leases.

I2SPI `CS_STROBE` frames SPI chip-select transactions; it is **not** a global fan synchronization edge. Precision cross-hub phase alignment must first be evaluated using timestamp exchange and scheduled application. If the measured uncertainty is too large, add a dedicated FAN_SYNC conductor or a reviewed harness revision; do not repurpose CS_STROBE. The standard eight-conductor I2SPI cable already allocates its conductors to power/ground, SPI, CS_STROBE and I2C.

The protocol's theoretical node/channel address count is not a throughput guarantee. Practical scale is bounded by selection and SPI transaction time, cable capacitance/signal integrity, node population, power distribution and host/hub CPU capacity. The first meaningful scale-out result is two real or faithfully emulated hubs with measured traffic and fault behavior.

## CI and verification gates

- Strict native C11 timing, controller, fan-hub protocol codec and portable endpoint-dispatch tests with warnings as errors.
- ESP-IDF 5.5.6 ESP32-S3 build.
- qemu_esp32 boot smoke with outputs disabled. The current QEMU S3 model does not certify LEDC waveform behavior or real electrical tach input.
- QEMU has a selector READY status qtest for the optional remote SPI-module path. Only if that path is selected, add the ESP32-S3 SPI-slave one-slot queue, request/poll exchange, endpoint/lease model and qtests before treating emulator coverage as transport verification.
- Physical validation with an oscilloscope/logic analyzer, independent tachometer, current/power measurement and acoustic capture.
- No claimed sub-50-µs cross-hub lock, stable fan startup, thermal safety, or dB reduction until measured on the target hardware.

## Deferred work

Physical carrier and fan characterization, optional remote-module selector/SPI endpoint and I2SPI host work, Core 0-to-Core 1 mailbox integration where required, clock discipline/FAN_SYNC, optional Master Router C5+S3, USB command protocol, NVS curves, TMP102/NTC acquisition, standalone thermal curve, ESP-NOW, Ethernet/PoE, independent hardware fault cutoff, acoustic measurements and 8-port/64-fan scaling remain open. None of the optional selector/transport work blocks the direct-wired four-port hub. The V1 source/build/boot gate does not close any of those hardware or multi-hub gates.
