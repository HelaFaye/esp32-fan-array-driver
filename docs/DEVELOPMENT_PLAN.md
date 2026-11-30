# Firmware development plan

## Governing project direction

This repository implements the hardware side of the MI50 cooling digital twin. The original handoff remains governing: simulator-first modeling has priority, and hardware/firmware are downstream integration. The current firmware work is an owner-directed M6 substage; it does not advance firmware ahead of the simulator's airflow, acoustic, thermal or browser priorities.

## Reference platform

The first hub is an ESP32-S3 SuperMini using ESP-IDF 5.5.6. The exact SuperMini vendor/batch/revision must be recorded before GPIO assignment. Firmware targets the ESP32-S3 SoC but uses an explicit board electrical/pin profile; no universal clone pinout is assumed.

## M6 staged implementation

| Stage | Scope | Status | Exit criteria |
|---|---|---|---|
| M6.0 | Establish firmware baseline and qemu_esp32 build/boot path | Existing baseline passed | Reproducible CI |
| M6.1 | Portable per-fan controller core | Implemented; new CI pending | Host tests for tach-derived RPM, startup, PI, anti-windup, slew, timeout, recovery and watchdog |
| M6.2 | ESP32-S3 MCPWM tach capture and local controller task | Implemented; ESP-IDF CI pending | Four-input capture, real resolution query, no synthetic tach tick |
| M6.3 | SuperMini GPIO/electrical board profile | Documentation and runtime collision checks added; exact map pending | Board revision, continuity-checked pins, PWM buffer and tach level shifter recorded |
| M6.4 | Thermal/fault inputs and independent hardware fallback | Not started | Sensor provenance, thresholds, fault injection and hardware-level response |
| M6.5 | Hub-to-hub protocol and transports | Architecture documented only | Versioned/leased command protocol, Wi-Fi/ESP-NOW and I2SPI tests, stale/lost-message behavior |
| M6.6 | Ethernet/PoE carrier option | Feasibility documented only | External SPI Ethernet and compliant PD/power design; power/thermal/EMC validation |
| M6.7 | Simulator, desktop and firmware integration | Not started | Shared fixtures/protocol schema and deterministic simulator-to-firmware test vectors |

## Controller implementation contract

- One independent controller state per fan.
- RPM comes from rising-edge capture timestamps and edge-index delta divided by configured pulses per revolution.
- Control updates occur at the configured task interval; the update interval does not synthesize tach samples.
- Output duty is clamped to the MCPWM-supported open interval, 0–10000 basis points excluding both endpoints.
- Startup, minimum-running and fallback duties must be characterized for the exact fan/electrical interface.
- Tach timeout/recovery and the control-update watchdog execute locally.
- Remote commands may update targets/configuration only through a later validated message interface; they never drive PWM directly.

## Transport contract

Wi-Fi/ESP-NOW is the first wireless candidate because ESP32-S3 already has wireless hardware. I2SPI remains a wired candidate, but existing I2SPI v3 selector semantics do not define this project's hub command or clock synchronization protocol. PoE is a later fixed-infrastructure option using external SPI Ethernet, magnetics and a compliant Powered Device/power-conversion front end. No transport enters the per-fan feedback loop.

## CI requirements

- Strict native C11 timing and controller tests with warnings as errors.
- ESP-IDF 5.5.6 ESP32-S3 build.
- qemu_esp32 boot smoke test with outputs disabled.
- Add qtests only when the emulator exposes relevant MCPWM behavior.
- Physical validation remains a separate gate; QEMU cannot validate GPIO waveforms or fan response.

## Deferred work

No remote communications, Wi-Fi/ESP-NOW link, I2SPI hub messages, Ethernet/PoE driver, thermal sensor path, independent hardware fault latch, secure configuration/update mechanism, phase-lock loop, measured fan tuning or physical hardware validation is included in this firmware increment.
