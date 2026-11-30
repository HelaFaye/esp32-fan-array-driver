# Firmware development plan

## Governing project direction

The full MI50 cooling project remains simulator-first. Firmware is downstream M6 hardware integration and must implement the simulator/system handoff's model contracts. This branch is an owner-directed firmware substage; it does not move hardware ahead of the simulator's airflow, frequency-domain acoustics, thermal modeling or browser workbench.

## Product topology from the original handoff

- Final target: one dual-MCU Master Router (ESP32-C5 for 5 GHz Wi-Fi 6/UI/network and ESP32-S3 for I2SPI host/master clock) plus modular fan hubs.
- First scale-out milestone: two four-port V1 hubs (eight fans) selected over one I2SPI chain. The wired I2SPI fabric is the primary expansion path for larger arrays; ESP-NOW is optional when a wired harness is not practical.
- Current dev target: ESP32-S3 SuperMini on a carrier board. The SuperMini itself does not provide the 12 V fan rail, open-drain fan PWM buffers or per-port current protection.

## Firmware milestones

| Stage | Scope | Status | Exit criteria |
|---|---|---|---|
| M6.0 | Baseline, ESP-IDF 5.5.6, qemu_esp32 boot path | Baseline passed | Reproducible CI and pinned emulator |
| M6.1 | Portable per-fan speed/phase controller | Implemented; native CI passed on integrated commit | Tests for RPM, repeated stable-RPM startup/recovery qualification, stagger/off, PI, anti-windup, phase wrap and correction direction, timeout/recovery and watchdog |
| M6.2 | Four-port V1 LEDC + PCNT + GPIO timestamp path | Source, ESP-IDF build and outputs-disabled QEMU boot passed | Physical waveform/tach validation and measured controller tuning |
| M6.3 | SuperMini + four-port carrier electrical profile | Proposed pin map documented; exact board/carrier pending | Confirm GPIO4–7/8–11 on exact board; 25 kHz buffer; 3.3 V tach conditioning; PD and fan power validation |
| M6.4 | Fan-hub SPI target protocol and Core 0 SPI-slave endpoint | Draft v0.1 documented; not implemented | Versioned frames, CRC, sequence, bounded commands, telemetry, leases and timestamp exchange |
| M6.5 | I2SPI host, selector nodes and Master Router S3 transport | Architecture adopted; not implemented | v3 I2C selection, SPI target selection, node identity, one-hot MISO and multi-chain tests |
| M6.6 | Hub clock discipline and optional FAN_SYNC hardware line | Not started | Timestamp exchange, uncertainty bounds, future commits, and separate sync edge if required |
| M6.7 | Standalone host/curve/temperature functions | Not started | USB CDC/WebHID protocol, NVS curves, TMP102/NTC, I2SPI lease-expiry standalone curve |
| M6.8 | Master Router S3+C5 and two-hub I2SPI validation | Not started | 20 MHz S3-slave/C5-master SPI plus req/ready signals; two hubs on one chain; measured command and telemetry budgets |
| M6.9 | Cross-hub phase/acoustic synchronization and array scaling | Not started | <50 µs target measured across hubs; two-chain test; only then scale toward 64 channels |
| M6.X | ESP-NOW alternate transport and PoE/Ethernet carrier | Optional architecture only | Authenticated wireless fallback; or PoE PD/isolated power and separate fan-power distribution |

## V1 real-time controller contract

- Core 0: fan-hub SPI-slave protocol, I2SPI lease/clock handling, USB host commands, local curves and temperature polling. Optional ESP-NOW is a secondary transport.
- Core 1: LEDC, PCNT/tach timestamp queue and speed/phase control task, nominal 1 kHz.
- One LEDC low-speed timer/channel per fan at 25 kHz and 10-bit resolution.
- One PCNT unit per fan counting falling tach edges; 1,000 ns default hardware glitch filter plus 2,000 µs default timestamp-ISR minimum-edge guard (configurable).
- GPIO negative-edge ISR records per-edge timestamp. The controller derives RPM from edge-index delta and measured elapsed time; it must not synthesize tach samples from the 1 kHz loop.
- One controller state per fan. Initial V1 uses a shared characterization profile for four identical fans but independent target RPM, phase target and startup delay.
- Mechanical phase term stays disabled until fan blade count and phase gain are measured. Positive phase error means late/lagging and must increase the speed request; negative means early/leading and must decrease it. Target offsets must respect the two-pulse/revolution ambiguity and half-pitch bound.
- Local tach/timeouts and thermal safety outrank any remote or acoustic command.
- Missing hardware/tuning data must leave outputs disabled rather than choose generic safe-looking constants.

## Inter-hub and power architecture

I2SPI v3 is the primary wired expansion path. One selected SPI target represents one local fan hub; the fan-hub-specific SPI application protocol carries setpoints, profiles, telemetry, sequence/CRC and finite command leases. The hub's local 1 kHz controller remains autonomous. I2SPI v3 selection, fan-hub SPI messages and physical phase synchronization are separate layers.

The Master Router S3 hosts I2C selection and SPI data; C5 remains the 5 GHz UI/network processor. Precision cross-hub phase alignment may require a dedicated FAN_SYNC line because I2SPI CS_STROBE is SPI transaction framing, not a global sync edge. ESP-NOW is an optional alternate for wireless installations, not the primary wired expansion fabric. PoE is a later fixed-installation option using external Ethernet and a compliant PD front end.

## CI and verification gates

- Strict native C11 timing and controller tests with warnings as errors.
- ESP-IDF 5.5.6 ESP32-S3 build.
- qemu_esp32 boot smoke with outputs disabled; the current QEMU S3 model does not certify LEDC waveform behavior.
- Physical validation with a scope/logic analyzer, independent tachometer, current/power measurement and acoustic capture.
- No claimed sub-50-µs cross-hub lock or dB reduction until measured across the target hardware.

## Deferred work

I2SPI host/selector firmware, fan-hub SPI target codec, generic fan-hub QEMU model, clock discipline/FAN_SYNC, Master Router C5+S3, USB command protocol, NVS curves, TMP102/NTC acquisition, standalone thermal curve, optional ESP-NOW, Ethernet/PoE, hardware fault cutoff, acoustic measurements and 8-port/64-fan scale are not part of the current V1 controller integration commit.
