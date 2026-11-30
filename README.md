# ESP32 Fan Array Driver

Firmware and timing software for a distributed fan array intended for active cooling of AMD Instinct MI50 hardware, with experimental synchronized acoustic/MIDI operation.

## System topology

Each local group of **three or four fans** is managed by one **ESP32-S3 control hub**. The hub owns the group timebase, phase schedule, tachometer/health aggregation, and local safety policy. The first hub implementation is sized for four fan channels.

Multiple hubs scale the system beyond one group. I2SPI is the planned scale-out interface for fan-control endpoints; it is not itself a PWM waveform or a fan-control command set.

## Project status

This branch contains a portable timing/event core, a host-tested fixed-point RPM controller, ESP32-S3 MCPWM PWM and tach-capture backends, architecture specifications, and a QEMU boot smoke-test target. Hardware pin assignments and live PWM outputs remain disabled by default until the exact hub board and fan electrical interfaces are verified.

The qemu_esp32 backend is pinned as a submodule. The current QEMU S3 model can boot firmware and emulate the existing I2SPI selection path, but it does not yet model MCPWM output waveforms. QEMU boot success is not a PWM timing validation.

## Key requirements

1. The local hub controls three or four fans as one synchronized timing group.
2. PWM phase offset is explicit per fan and updates are scheduled for a common epoch.
3. MIDI note events are timestamped; note-to-RPM/duty mapping comes from measured, per-fan acoustic calibration rather than an assumed universal fan response.
4. Cooling safety has priority over all audio/performance requests.
5. Tachometer measurements, commanded duty, applied duty, and simulated values are separate data fields.
6. I2SPI is a selection/control-plane foundation; the fan-specific SPI data protocol and timing synchronization extension are separate specifications.
7. No physical safety, acoustic quality, EMC, or thermal claim is made from simulation.

## Layout

- components/fan_timing: portable C phase, event-queue, and MIDI pitch primitives.
- components/fan_controller: fixed-point PI, startup sequencing, tach timeout/recovery and update-gap watchdog.
- components/fan_tach: MCPWM capture ISR and bounded task queue; queries actual capture clock resolution.
- main: ESP-IDF hub boot target and Kconfig hardware profile; fan outputs remain disabled by default.
- components/fan_mcpwm: optional four-channel MCPWM backend with common GPIO sync and duty-only period-boundary updates.
- tests: native C tests for deterministic timing behavior.
- docs: architecture, I2SPI adaptation, phase/MIDI, and verification boundaries.
- qemu_esp32: pinned emulator test backend.

See the Architecture, SuperMini board profile, multi-hub transports, I2SPI integration, Phase and MIDI, Development plan, Progress and Validation documents in docs/.
