# ESP32 Fan Array Driver

Firmware and timing software for the modular fan-array controller described in the MI50 cooling digital-twin handoff.

## Current hardware milestone: four-port V1

The first hub is a **four-fan ESP32-S3 SuperMini-based controller**. It is the reduced-size V1 milestone from the original plan: validate independent RPM control, rotor-phase correction, 25 kHz fan PWM and tach acquisition before scaling through a wired I2SPI fan-hub network.

The SuperMini is the MCU development board, not a fan-power board. A carrier PCB is still required for the 12 V fan rail, per-port current protection, 5 V-compatible open-drain PWM buffers, 3.3 V tach pull-ups/conditioning, USB-C power negotiation and appropriate grounding.

## Local firmware architecture

- **Core 0:** planned I2SPI SPI-target protocol, USB-C host protocol, local fan curves, sensors and housekeeping.
- **Core 1:** pinned real-time fan task; LEDC PWM writes, tach-event processing and per-fan speed/phase control. The intended update rate is 1 kHz.
- **LEDC:** one independent low-speed timer and channel per fan; 25 kHz carrier, 10-bit duty resolution.
- **PCNT:** one hardware pulse counter per tach input, counting falling edges with a configurable glitch filter (V1 default 1,000 ns).
- **GPIO ISR:** falling-edge timestamps from `esp_timer_get_time()`; a bounded queue passes edge index and timestamp to Core 1. The edge index advances even if the queue drops an entry.
- **Controller:** portable fixed-point RPM PI, startup delay/boost/qualification, duty slew, anti-windup, tach timeout/recovery and control-task watchdog. Optional mechanical phase correction is separately gated by blade count, target phase, RPM tolerance and a non-zero calibrated phase gain.

The four LEDC timers, eight LEDC channels and four PCNT units available on ESP32-S3 are sufficient for the four-port V1 allocation. The implementation uses four timers/channels and four PCNT units. The target-specific resources and behavior must still be checked on the actual board. <Cite refs={["turn392984search0","turn327420search2"]} />

## Larger arrays: I2SPI wired scale-out

For larger wired arrays, the intended expansion path is **I2SPI v3 selection plus a fan-hub-specific SPI protocol**:

- The Master Router's ESP32-S3 is the I2SPI host (I2C master for target selection, SPI master for data).
- Each four-port fan hub is one SPI target. A small I2SPI selector node gates that hub's chip select; the selected hub receives configuration and returns telemetry.
- Each hub continues to close its own 1 kHz RPM/phase loops and enforce local safety. I2SPI carries setpoints, profiles, leases, synchronization metadata and telemetry—not raw tach edges or per-tick PWM writes.
- The Master Router's ESP32-C5 remains the 5 GHz Wi-Fi 6/UI/network processor and communicates with the S3 coordinator over the planned local SPI link.
- The reference I2SPI selector cable is **not** a fan-power cable. Every hub has a separately engineered fan supply and local protection.

The reference protocol's 240-target-per-chain and 1,680-target-per-shared-I2C-bus figures are addressing ceilings, not validated fan capacities. With one reference single-channel selector node per four-port hub, the mapping is 15 hubs (60 fan channels) per chain and at most 7 chains (105 hubs / 420 fan channels) on one shared I2C bus before practical bus-time, cable, power and signal-integrity limits. This is an architectural mapping, not a tested capacity claim. See [I2SPI integration](docs/I2SPI_INTEGRATION.md) and the [fan-hub SPI protocol draft](docs/FAN_HUB_SPI_PROTOCOL.md).

## Current status

The portable controller and the LEDC/PCNT/GPIO ISR integration are committed on `wip/fan-rpm-controller`. CI run [46540801591](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46540801591) passed strict native timing/controller tests, the ESP-IDF 5.5.6 ESP32-S3 build and qemu_esp32 boot smoke with outputs disabled. The fan-hub SPI V1 frame contract and portable codec are now implemented in `75e7ceb`; the codec's first CI run is pending. See [Progress](docs/PROGRESS.md) for the exact verification boundary.

Live controller output remains opt-in and defaults off. The fan characterization values, board GPIO assignment, PWM buffer polarity, tach electrical interface and phase-loop gains have no guessed runtime defaults. No physical fan, SuperMini, I2SPI or fan-hub SPI validation is claimed.

See [Development plan](docs/DEVELOPMENT_PLAN.md), [Progress](docs/PROGRESS.md), [Firmware controller](docs/FAN_CONTROLLER_FIRMWARE.md), [SuperMini board profile](docs/BOARD_PROFILE_ESP32_S3_SUPERMINI.md), [Architecture](docs/ARCHITECTURE.md), [Multi-hub transports](docs/MULTI_HUB_TRANSPORTS.md), [I2SPI integration](docs/I2SPI_INTEGRATION.md), and [Validation](docs/VALIDATION.md).
