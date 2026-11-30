# System architecture

_Status: implementation architecture; physical interfaces remain provisional._

## 1. Hub topology

The first reference hub is an **ESP32-S3 SuperMini** managing **four fans** (the MCPWM output layer also retains three-channel support). The first hub supports four logical fan channels, with three-channel operation also supported. Each hub is an independent timing and safety domain.

A larger cooling system is built by adding another hub for each additional group of three or four fans. A supervisory application may coordinate configuration, monitoring, and a shared playback timeline, but must not be in the local cooling control loop.

| Layer | Responsibility |
|---|---|
| Supervisory host | Configuration, visualization, logging, acoustic calibration, MIDI-file loading, group-level playback orchestration |
| ESP32-S3 hub | Local clock, synchronized PWM phase plan, scheduled setpoint updates, tachometer acquisition, per-fan health, thermal/fault override |
| Fan endpoint | The physical output/tach channel, either directly driven by the hub or exposed through a fan module |
| I2SPI expansion | Selects one remote fan endpoint for SPI data transactions; scales the number of endpoints without requiring one hub GPIO chip-select per endpoint |

The initial configuration is one ESP32-S3 SuperMini hub plus four fans. Each hub owns its local RPM loop and remains operational without a supervisory host or peer hubs. Inter-hub messaging is a supervisory setpoint/telemetry/clock plane, not part of local cooling feedback. Wi-Fi/ESP-NOW, I2SPI-based wiring and Ethernet/PoE are separate transport options.

## 2. Local real-time domain

The hub owns a monotonic 64-bit microsecond timebase. A timing core converts a desired phase fraction to timer ticks and maintains a bounded, stable event queue ordered by absolute deadline. The hardware backend must apply all members of a synchronized update at a defined timer boundary, not by issuing sequential GPIO writes from a task.

The hardware-independent timing and fixed-point PI controller cores are host-testable. The opt-in ESP-IDF backend allocates one PWM timer/operator/comparator/generator per fan and uses a shared external GPIO sync input for phase setup across MCPWM groups. Duty requests are staged for each channel's next timer-zero event without re-triggering phase sync. The tach backend allocates three MCPWM capture channels in group 0 and the fourth in group 1. ESP-IDF's requested capture resolution is not trusted on ESP32-S3; firmware queries the actual APB-derived resolution. PWM and controller tasks remain disabled by default.

The ESP32-S3 has two MCPWM peripherals; the Technical Reference Manual describes three PWM timers and three PWM operators per MCPWM peripheral. ESP-IDF 5.5 documents timer synchronization with configurable phase and GPIO/timer sync sources. These capabilities are a strong fit for the local phase engine, but a four-channel configuration across both MCPWM groups must be verified on hardware. Cross-group sync sources are independent, so do not assume a single internal sync object spans both groups. An externally routed sync edge may be needed if the selected implementation uses both groups.

References:
- [ESP-IDF 5.5 ESP32-S3 MCPWM guide](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/api-reference/peripherals/mcpwm.html)
- [ESP32-S3 Technical Reference Manual, MCPWM chapter](https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf)

## 3. Phase semantics

The phase value is a normalized fraction of the configured PWM period, represented as Q0.16. Phase 0 is the reference edge; 0x4000, 0x8000, and 0xC000 are quarter-cycle, half-cycle, and three-quarter-cycle offsets. A helper can distribute N channels evenly.

This is **control-waveform phase staggering**. It does not synchronize fan rotor positions, BLDC commutation, or mechanical blade position. Nor does it guarantee a reduction in supply-current ripple: that depends on the fan's electrical interface and internal power stage and must be measured.

A PWM period, polarity, duty interpretation, safe idle level, and electrical output stage are properties of the selected fan and driver circuit. No 25 kHz or other frequency is hard-coded as a hardware fact in this prototype.

## 4. Multi-hub transports

See [MULTI_HUB_TRANSPORTS.md](MULTI_HUB_TRANSPORTS.md). Wi-Fi is the first no-add-on wireless candidate. I2SPI provides a wired selector/data-plane reference but needs a project-specific fan-hub command and timing protocol. PoE is a larger-array option requiring external SPI Ethernet and a separate compliant Powered Device/power-conversion design; it is not a built-in SuperMini feature.

## 5. I2SPI scale-out

I2SPI v3 contributes a one-hot target-selection mechanism: a shared I2C control address selects one node/channel, then the host uses a shared SPI data bus to communicate with the selected target. The reference implementation defines up to 15 node IDs and 16 channels per node, while practical throughput, cable loading, and node hardware impose lower limits.

The current I2SPI v3 protocol selects targets and gates chip-select/SCL paths. It does not define fan PWM registers, tach telemetry, timed output commits, MIDI events, or a common clock across fan endpoints. Those belong to this project's fan-specific SPI protocol.

A fan-control endpoint behind I2SPI must expose a suitable SPI target that can receive fan-control commands and locally execute scheduled outputs, or the hardware must provide an equivalent control path. The exact node MCU/output-stage design is still open. Do not assume the reference ATtiny412 sensor-node board can generate fan PWM; it is a sensor selection node and its documented reference MCU does not provide the required SPI slave function.

The reference I2SPI v3 cable pinout and electrical assumptions are not automatically approved for a fan harness. Fan motor power, switching noise, cable gauge, protection, and return-current paths require a separate electrical design.

Reference implementation/specification:
- [SlimeVR-Tracker-ESP I2SPI v3 specification](https://github.com/SlimeVR/SlimeVR-Tracker-ESP/blob/main/docs/I2SPI.md)
- [I2SPI shared protocol constants](https://github.com/SlimeVR/SlimeVR-Tracker-ESP/blob/main/src/sensorinterface/ATTinyCSProtocol.h)
- [qemu_esp32 I2SPI model and qtests](https://github.com/HelaFaye/qemu_esp32/blob/master/patches/espressif-qemu/0030-icm45686-spi-and-i2spi-chain-SlimeVR-s-IMUs-on-I2SPI.patch)

## 6. Multi-hub synchronization

Each hub has its own local clock and phase domain. A common MIDI timeline across hubs requires a clock-distribution design with bounded offset and drift. I2SPI v3 does not provide this. Candidates include a dedicated shared sync edge with hardware capture or a network time-sync protocol with measured error bounds. Neither is selected yet.

A hub must remain safe and operational if the supervisory host or another hub disappears. Group-level playback may stop or degrade, but local cooling must not.

## 7. Safety priority

Priority order is:

1. Hardware fault handling and fan electrical protection.
2. Local thermal policy and minimum/maximum validated operating envelope.
3. Tach/stall detection and communications-loss handling.
4. User speed requests and phase schedule.
5. MIDI/acoustic playback.

Audio requests may never force a fan below its validated cooling minimum or outside its electrical/thermal limits. A fault or cooling override cancels or suspends the affected audio event and applies the locally validated cooling response.
