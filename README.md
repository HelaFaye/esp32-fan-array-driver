# ESP32 Fan Array Driver

Firmware and timing software for the modular fan-array controller described in the MI50 cooling digital-twin handoff.

## Current hardware milestone: four-port V1

The first hub is a **direct-wired four-fan ESP32-S3 SuperMini-based controller**. Validate independent RPM control, rotor-phase correction, 25 kHz fan PWM and tach acquisition locally. All four fans connect directly to the hub's carrier through their own PWM and tach interfaces; no ATtiny412 selector is needed.

The SuperMini is the MCU development board, not a fan-power board. A carrier PCB is still required for the 12 V fan rail, per-port current protection, 5 V-compatible open-drain PWM buffers, 3.3 V tach pull-ups/conditioning, USB-C power negotiation and appropriate grounding.

## Local firmware architecture

- **Core 0:** USB host protocol, local fan curves, sensors and housekeeping. The SPI-target protocol and I2SPI leases are optional features only if remote SPI-capable fan-controller modules are later adopted.
- **Core 1:** pinned real-time fan task; LEDC PWM writes, tach-event processing and per-fan speed/phase control. The intended update rate is 1 kHz.
- **LEDC:** one independent low-speed timer and channel per fan; 25 kHz carrier, 10-bit duty resolution.
- **PCNT:** one hardware pulse counter per tach input, counting falling edges with a configurable glitch filter (V1 default 1,000 ns).
- **GPIO ISR:** falling-edge timestamps from `esp_timer_get_time()`; a bounded queue passes edge index and timestamp to Core 1. The edge index advances even if the queue drops an entry.
- **Controller:** portable fixed-point RPM PI, startup delay/boost/qualification, duty slew, anti-windup, tach timeout/recovery and control-task watchdog. Optional mechanical phase correction is separately gated by blade count, target phase, RPM tolerance and a non-zero calibrated phase gain.

The ESP32-S3 provides four LEDC timers and eight LEDC channels, plus four independent PCNT units. The four-port V1 allocation uses four LEDC timer/channel pairs and four PCNT units. These are SoC peripheral limits, not proof of the exact SuperMini board's exposed GPIO routing. See Espressif's [ESP-IDF v5.5 LEDC documentation](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/api-reference/peripherals/ledc.html) and [ESP32-S3 datasheet, PCNT section](https://documentation.espressif.com/esp32_s3_datasheet_en.pdf#page=58).

## Optional remote-module expansion: I2SPI

The four-port hub does not use I2SPI: its fans are wired directly to its local ESP32-S3 carrier. Scaling beyond four fans does not automatically require an ATtiny selector. Add another locally intelligent fan-control hub or design a higher-port direct-wired carrier, according to the required fan count and wiring.

I2SPI v3 is retained as an **optional** transport if we later choose remote SPI-capable fan-controller modules:

- The Master Router's ESP32-S3 would be the I2SPI host (I2C master for target selection, SPI master for data).
- Each selected SPI target would be a remote fan-controller module, not a bare four-pin fan. That module must provide its own local PWM/tach interfaces and fan-control logic.
- The ATtiny selector only gates the remote module's chip select; it does not drive PWM or read tach signals.
- Each remote module would retain its local RPM/phase loops and safety behavior. The bus would carry bounded setpoints and telemetry, not raw tach edges or per-tick PWM writes.
- The Master Router's ESP32-C5 remains the proposed 5 GHz Wi-Fi 6/UI/network processor and would communicate with the S3 coordinator over a planned local SPI link.
- The I2SPI selector cable is **not** a fan-power cable. Fan supplies and protection remain local to each fan-controller module.

The I2SPI addressing limits are not fan-count or throughput guarantees. See [optional I2SPI integration](docs/I2SPI_INTEGRATION.md) and the [remote-module SPI protocol draft](docs/FAN_HUB_SPI_PROTOCOL.md).

## Current status

The portable controller and the LEDC/PCNT/GPIO ISR integration are committed on `wip/fan-rpm-controller`. The fan-hub protocol codec and portable endpoint dispatcher have also been implemented and covered by strict native tests. Current CI results and the exact hardware/emulator verification boundaries are tracked in [Progress](docs/PROGRESS.md).

Live controller output remains opt-in and defaults off. The fan characterization values, board GPIO assignment, PWM buffer polarity, tach electrical interface and phase-loop gains have no guessed runtime defaults. No physical fan, SuperMini, I2SPI or fan-hub SPI validation is claimed.

Host-side fan acoustic capture analysis (BPF spectrum, tachometer step response and fixed-carrier duty-modulation tone analysis) is provided by [tools/fan_audio_capture.py](tools/fan_audio_capture.py); see [the capture guide](docs/FAN_AUDIO_CAPTURE_TOOL.md). PWM carrier restrictions and the separate fixed-carrier duty-modulation hypothesis are documented in [FAN_PWM_AUDIO_RESEARCH.md](docs/FAN_PWM_AUDIO_RESEARCH.md). The tool does not control fans or infer safe operating limits.

See [Development plan](docs/DEVELOPMENT_PLAN.md), [Progress](docs/PROGRESS.md), [Firmware controller](docs/FAN_CONTROLLER_FIRMWARE.md), [SuperMini board profile](docs/BOARD_PROFILE_ESP32_S3_SUPERMINI.md), [Architecture](docs/ARCHITECTURE.md), [Multi-hub transports](docs/MULTI_HUB_TRANSPORTS.md), [I2SPI integration](docs/I2SPI_INTEGRATION.md), and [Validation](docs/VALIDATION.md).
