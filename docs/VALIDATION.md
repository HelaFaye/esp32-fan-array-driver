# Validation plan and claim boundaries

## Software verification

| Layer | Test | What success establishes |
|---|---|---|
| Codec C unit tests | COBS, CRC known vector, length checks, round trips, corrupted frames | C implementation conforms to the defined byte format for tested cases |
| Independent Python model | Python codec and node-state tests | Independent peer/model behavior and deterministic watchdog transitions |
| Firmware build | ESP-IDF 5.5.6, ESP32-S3 target | Application compiles against the pinned SDK |
| QEMU integration | Boot actual ESP32-S3 firmware; exchange frames over UART1 with Python peer | Firmware startup, UART byte transport, framing, sequence correlation, heartbeat/status response handling, malformed-frame rejection, timeout reporting |
| Physical characterization | Logic analyzer, scope, tach measurement, power instrumentation | Only this layer can validate electrical waveforms and actual fan behavior |

## QEMU integration details

The QEMU check uses the esp32s3-supermini board and connects the emulated UART1 chardev to qemu/check.py. The Python peer implements a virtual fan node independently from the C firmware codec. The check verifies:

- the firmware boots and announces protocol v1 readiness;
- PING, HEARTBEAT, and GET_STATUS frames are emitted and decoded by the peer;
- the peer returns PONG, HEARTBEAT_ACK, and STATUS frames;
- the firmware logs matched replies and decoded capability/status fields;
- a deliberately corrupted response is rejected;
- a missing valid PONG leads to a bounded timeout report.

The QEMU board model is not an analog fan or an RS-485 transceiver. UART chardev exchange does not establish physical bus direction timing, line bias, termination, common-mode tolerance, EMC behavior, or cable limits.

The pinned QEMU documentation also records that LEDC waveform output is not yet implemented on GPIO. No PWM output timing claim is made by this milestone.

## Hardware gates before connecting fans

1. Identify the exact ESP32-S3 SuperMini board revision and produce a checked pin/resource map.
2. Select node MCU and transceiver; verify the transceiver's logic levels and failsafe behavior.
3. Design and review bus topology, termination, bias, connector pinout, cable, protection, and ground reference.
4. Verify fan connector pinout, PWM frequency/polarity/electrical interface, tach output type/pull-up, and supply envelope from the exact manufacturer documentation.
5. Define each fan's startup, minimum stable duty, stall threshold, and safe communications-loss behavior from datasheet evidence and bench measurements.
6. Test PWM and tach waveforms with a logic analyzer/oscilloscope; test node reset and bus-loss behavior with fans disconnected before applying motor power.
7. Validate current limiting, overcurrent protection, fusing, thermal behavior, and fault isolation.
8. Run long-duration tests and compare telemetry against independent instruments.

Do not connect a fan array or make cooling-safety claims based solely on software tests or QEMU.
