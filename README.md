# ESP32 Fan Array Driver

Firmware and timing software for the modular fan-array controller described in the MI50 cooling digital-twin handoff.

## Current hardware milestone: four-port V1

The first hub is a **four-fan ESP32-S3 SuperMini-based controller**. It is the reduced-size V1 milestone from the original plan: validate independent RPM control, rotor-phase correction, 25 kHz fan PWM, tach acquisition and then multi-hub synchronization using two four-port hubs before committing to the eight-port/64-fan hardware.

The SuperMini is the MCU development board, not a fan-power board. A carrier PCB is still required for the 12 V fan rail, per-port current protection, 5 V-compatible open-drain PWM buffers, 3.3 V tach pull-ups/conditioning, USB-C power negotiation and appropriate grounding.

## Firmware architecture

- **Core 0:** reserved for the future 2.4 GHz Wi-Fi/ESP-NOW stack, master-clock PLL, USB-C host protocol, local flash curves and sensor/housekeeping work.
- **Core 1:** pinned real-time fan task; LEDC PWM writes, tach-event processing and per-fan speed/phase control. The intended update rate is 1 kHz.
- **LEDC:** one independent low-speed timer and channel per fan; 25 kHz carrier, 10-bit duty resolution.
- **PCNT:** one hardware pulse counter per tach input, counting falling edges with a configurable glitch filter (V1 default 1,000 ns).
- **GPIO ISR:** falling-edge timestamps from `esp_timer_get_time()`; a bounded queue passes edge index and timestamp to Core 1. The edge index advances even if the queue drops an entry.
- **Controller:** portable fixed-point RPM PI, startup delay/boost/qualification, duty slew, anti-windup, tach timeout/recovery and control-task watchdog. Optional mechanical phase correction is separately gated by blade count, target phase, RPM tolerance and a non-zero calibrated phase gain.

The four LEDC timers, eight LEDC channels and four PCNT units available on ESP32-S3 are sufficient for the four-port V1 allocation. The implementation uses four timers/channels and four PCNT units. The target-specific resources and behavior must still be checked on the actual board. <Cite refs={["turn392984search0","turn327420search2"]} />

## Current status

The portable controller and the LEDC/PCNT/GPIO ISR integration are committed on `wip/fan-rpm-controller`. Strict native timing/controller CI has passed on the current integration commit. ESP-IDF build and QEMU boot verification are tracked separately in [Progress](docs/PROGRESS.md).

Live controller output remains opt-in and defaults off. The fan characterization values, board GPIO assignment, PWM buffer polarity, tach electrical interface and phase-loop gains have no guessed runtime defaults. No physical fan or SuperMini validation is claimed.

## Multi-hub direction

The full target remains one ESP32-C5 + ESP32-S3 Master Router and up to eight fan hubs. The first test is two four-port hubs and one S3 clock/ESP-NOW coordinator. The C5 handles 5 GHz Wi-Fi 6 UI/network traffic; the S3 handles the 2.4 GHz real-time coordination plane. I2SPI remains an alternate wired expansion/control path. Ethernet/PoE is an optional later carrier-board direction, not a current SuperMini feature.

See [Development plan](docs/DEVELOPMENT_PLAN.md), [Progress](docs/PROGRESS.md), [Firmware controller](docs/FAN_CONTROLLER_FIRMWARE.md), [SuperMini board profile](docs/BOARD_PROFILE_ESP32_S3_SUPERMINI.md), [Architecture](docs/ARCHITECTURE.md), [Multi-hub transports](docs/MULTI_HUB_TRANSPORTS.md), and [Validation](docs/VALIDATION.md).
