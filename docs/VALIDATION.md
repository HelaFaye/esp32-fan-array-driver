# Validation plan

## Current software tests

| Test layer | Verification | Claim allowed |
|---|---|---|
| Native C timing tests | Phase fractions, 3/4-channel staggering, PWM tick conversion, event ordering/capacity, MIDI frequency and blade-pass estimate | Deterministic portable timing math for tested inputs |
| Native C controller tests | RPM from edge-index/timestamp deltas, startup timing, fixed-point PI, anti-windup, duty slew, tach timeout/recovery and update-gap watchdog | Host-tested controller state machine; not fan tuning or physical safety validation |
| MCPWM backend build | ESP-IDF build compiles the optional MCPWM timer/operator/comparator/generator and shared-sync path; disabled by default | Driver API and firmware integration compile; not waveform verification |
| MCPWM profile validation | Full startup profile and each duty-only vector are range-checked before comparator updates; exact 0% and 100% remain rejected | Input range validation; per-channel timer-zero commits are not a cross-channel atomic latch |
| ESP-IDF build | ESP32-S3 firmware against ESP-IDF 5.5.6 | Firmware build compatibility |
| qemu_esp32 boot smoke test | Real ESP32-S3 image boots and logs hub readiness | CPU/boot/log path works in the pinned emulator |
| MCPWM capture build | Four tach capture inputs are allocated as 3+1 across the two ESP32-S3 MCPWM groups, using the queried APB capture resolution | ESP-IDF driver integration only; no physical tach signal validation |
| qemu_esp32 I2SPI qtests | Existing I2SPI selection model tests | The emulator's selection-plane model behaves as those qtests specify |
| MCPWM QEMU work (planned) | PWM edges and phase measured in VCD | Only after MCPWM model and its qtests exist |
| Hardware tests | Logic analyzer, tachometer, oscilloscope, current/power analyzer, microphone/spectrum analysis | Physical PWM phase, fan response, acoustic playback, safety behavior |

## QEMU limits

The pinned qemu_esp32 revision includes an I2SPI selection model and an I2SPI qtest suite for ICM-45686 sensor chains. It does not yet model MCPWM output waveforms. The S3 board documentation also records LEDC register writes but no LEDC waveform on GPIO. Therefore the current emulator can boot the hub firmware and exercise existing digital peripherals, but cannot certify PWM phase, duty edge placement, fan response, or acoustic output.

The next emulator work item is an ESP32-S3 MCPWM model that exposes timer, operator, comparator, generator, GPIO routing, sync, and capture behavior sufficiently for firmware integration. The hub backend currently leaves outputs disabled in QEMU because that model does not yet exist. The model must be checked against ESP-IDF register/API behavior and qtests, then validated against real captures.

## Hardware gates

1. Record exact ESP32-S3 board/module revision, GPIO routing, strapping pins, and peripheral conflicts.
2. Confirm which MCPWM timers/groups and sync sources can drive all four channels with the required phase relationship; measure cross-group synchronization if used.
3. Verify fan PWM electrical interface, frequency range, polarity, pull-up/open-drain requirements, tach output type, pulse count per revolution, startup behavior, and safe operating limits from the exact fan datasheets.
4. Validate any fan output transistor/buffer, protection, ground return, and isolation.
5. Measure PWM frequency/duty/phase across all channels simultaneously.
6. Measure tach RPM against an independent optical tachometer over the full operating range.
7. Measure acoustic spectrum and note response; generate a per-fan calibrated MIDI map.
8. Prove fan-local response to hub reset, host loss, tach loss, and over-temperature with fan power/current limited during bring-up.
9. Run simultaneous audio/cooling tests and prove thermal override always wins.

The current reference platform is the ESP32-S3 SuperMini. Board clones vary; verify the exact board revision and GPIO map using BOARD_PROFILE_ESP32_S3_SUPERMINI.md. Tach signals require conditioning/level shifting appropriate to the fan. The configured fallback duty is a software command, not an independent hardware safety mechanism. No fan hardware should be connected based solely on the software scaffold or QEMU results.
