# Firmware development plan

## Governing project direction

The full MI50 cooling project remains simulator-first. Firmware is downstream M6 hardware integration and must implement the simulator/system handoff's model contracts. This branch is an owner-directed firmware substage; it does not move hardware ahead of the simulator's airflow, frequency-domain acoustics, thermal modeling or browser workbench.

## Product topology from the original handoff

- Final target: one dual-MCU Master Router (ESP32-C5 for 5 GHz Wi-Fi 6/UI/network and ESP32-S3 for master clock/2.4 GHz ESP-NOW/USB) plus up to eight fan hubs, each eventually handling eight 4-pin fans.
- First hardware milestone: a four-port V1 fan hub. Two four-port hubs plus one S3 master provide an eight-fan testbed for ESP-NOW timing and rotor-phase validation.
- Current dev target: ESP32-S3 SuperMini on a carrier board. The SuperMini itself does not provide the 12 V fan rail, open-drain fan PWM buffers or per-port current protection.

## Firmware milestones

| Stage | Scope | Status | Exit criteria |
|---|---|---|---|
| M6.0 | Baseline, ESP-IDF 5.5.6, qemu_esp32 boot path | Baseline passed | Reproducible CI and pinned emulator |
| M6.1 | Portable per-fan speed/phase controller | Implemented; native CI passed on integrated commit | Tests for RPM, repeated stable-RPM startup/recovery qualification, stagger/off, PI, anti-windup, phase wrap and correction direction, timeout/recovery and watchdog |
| M6.2 | Four-port V1 LEDC + PCNT + GPIO timestamp path | Implemented in source; ESP-IDF/QEMU CI pending | Build, outputs-disabled QEMU boot and hardware waveform/tach test |
| M6.3 | SuperMini + four-port carrier electrical profile | Proposed pin map documented; exact board/carrier pending | Confirm GPIO4–7/8–11 on exact board; 25 kHz buffer; 3.3 V tach conditioning; PD and fan power validation |
| M6.4 | Hub Core 0 ESP-NOW and local clock PLL | Not started | Follow-up/delay protocol, bounded offset/drift/jitter and stale/outlier handling |
| M6.5 | Authenticated array pairing and hub command protocol | Not started | Array ID, LMK/HMAC plan, monotonic sequence/replay checks, versioned packet bounds |
| M6.6 | Standalone host/curve/temperature functions | Not started | USB CDC/WebHID protocol, NVS curves, TMP102/NTC, master-loss standalone curve |
| M6.7 | Master Router S3+C5 | Not started | 20 MHz S3-slave/C5-master SPI plus req/ready signals; 5 GHz UI/network isolated from real-time control |
| M6.8 | Two-hub acoustic synchronization | Not started | <50 µs target tested with captures across two hubs, then RPM/phase and spectral A/B bench evidence |
| M6.9 | Eight-port hubs / 64-fan scale | Later | High-current V2 carrier, 8-channel electrical validation, eight-hub RF/telemetry scale test |
| M6.X | I2SPI wired option and PoE/Ethernet carrier | Architecture option only | Fan-specific I2SPI protocol; PoE PD/isolated power and power-distribution validation |

## V1 real-time controller contract

- Core 0: radio/protocol, clock discipline, USB host commands, curves and temperature polling.
- Core 1: LEDC, PCNT/tach timestamp queue and speed/phase control task, nominal 1 kHz.
- One LEDC low-speed timer/channel per fan at 25 kHz and 10-bit resolution.
- One PCNT unit per fan counting falling tach edges; 1,000 ns default hardware glitch filter plus 2,000 µs default timestamp-ISR minimum-edge guard (configurable).
- GPIO negative-edge ISR records per-edge timestamp. The controller derives RPM from edge-index delta and measured elapsed time; it must not synthesize tach samples from the 1 kHz loop.
- One controller state per fan. Initial V1 uses a shared characterization profile for four identical fans but independent target RPM, phase target and startup delay.
- Mechanical phase term stays disabled until fan blade count and phase gain are measured. Positive phase error means late/lagging and must increase the speed request; negative means early/leading and must decrease it. Target offsets must respect the two-pulse/revolution ambiguity and half-pitch bound.
- Local tach/timeouts and thermal safety outrank any remote or acoustic command.
- Missing hardware/tuning data must leave outputs disabled rather than choose generic safe-looking constants.

## Inter-hub and power architecture

ESP-NOW is the primary planned 2.4 GHz coordination path. The S3 master uses a two-step sync timestamp and round-robin delay measurement to discipline the hub local time; 500 ms sync and less-than-50-µs inter-hub offset are design targets requiring real measurement. Array pairing and authenticated command handling must be added before open-air multi-array use.

I2SPI remains an alternate wired selector/control path; it needs a fan-specific command, timestamp/lease and clock extension. PoE is a later fixed-installation option using external Ethernet and a compliant PD front end. Neither transport may enter the local fan feedback loop.

## CI and verification gates

- Strict native C11 timing and controller tests with warnings as errors.
- ESP-IDF 5.5.6 ESP32-S3 build.
- qemu_esp32 boot smoke with outputs disabled; the current QEMU S3 model does not certify LEDC waveform behavior.
- Physical validation with a scope/logic analyzer, independent tachometer, current/power measurement and acoustic capture.
- No claimed sub-50-µs cross-hub lock or dB reduction until measured across the target hardware.

## Deferred work

Wi-Fi/ESP-NOW, software PLL, authenticated pairing, Master Router, USB command protocol, NVS curves, TMP102/NTC acquisition, standalone thermal curve, I2SPI command layer, Ethernet/PoE, hardware fault cutoff, acoustic measurements and 8-port/64-fan scale are not part of the current V1 controller integration commit.
