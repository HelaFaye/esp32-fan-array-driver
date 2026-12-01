# I2SPI integration for larger fan arrays

_Status: I2SPI v3 is the selected wired expansion path. This document adapts its selection plane to fan hubs; it does not claim that fan control over I2SPI is already implemented._

## 1. Architecture decision

Use **I2SPI as the primary wired scale-out fabric** for larger fan arrays.

- The Master Router ESP32-S3 is the I2SPI host: I2C master for selection, SPI master for fan-hub data.
- Each four-port ESP32-S3 fan hub is one SPI peripheral target.
- A separate I2SPI selector node gates that hub's active-low SPI chip-select.
- The selected hub receives setpoint/profile requests and returns telemetry; its own Core 1 continues local 1 kHz control.
- The Master Router ESP32-C5 remains the UI/network processor. ESP-NOW is an optional wireless alternative, not the default wired expansion path.

The four-port V1 hub remains useful as a standalone controller. I2SPI is a scale-out layer added between the Master Router and multiple autonomous hubs.

## 2. What is reused unchanged from I2SPI v3

The [normative I2SPI v3 specification](https://github.com/HelaFaye/SlimeVR-Tracker-ESP/blob/main/docs/I2SPI.md) defines selection separately from data:

- one shared 7-bit I2C address per chain;
- exact three-byte I2C frames: opcode, target, value;
- target byte `(node_id << 4) | channel`;
- node IDs 1–15 and channels 0–15;
- one-hot arming;
- a shared SPI SCK/MOSI/MISO bus; and
- `CS_STROBE` to frame the selected target's chip-select in hardware.

The selector MCU does not carry fan data and does not perform fan control. The SPI data goes directly between the Router and the selected fan-hub SPI target.

## 3. Fan-hub target mapping

One selected target represents **one fan-hub MCU**. The initial mapping is one four-port hub per one-channel selector node:

| I2SPI target | SPI device selected | Local fan channels |
|---|---|---:|
| node 1 / channel 0 | fan hub 1 ESP32-S3 SPI slave | 4 |
| node 2 / channel 0 | fan hub 2 ESP32-S3 SPI slave | 4 |
| ... | ... | ... |
| node 15 / channel 0 | fan hub 15 ESP32-S3 SPI slave | 4 |

The reference ATtiny412 selector has one channel, so it maps naturally to one SPI fan-hub target. ATtiny414/814/1614-class nodes or external gating can provide more channels per selector node, but that is a later hardware choice. The target's ESP32-S3 must implement SPI slave mode and must not drive MISO while deselected. If the S3 SPI peripheral does not guarantee the required high-impedance behavior in the chosen configuration, add a reviewed tri-state buffer.

Addressing ceilings:
- I2SPI v3: 15 nodes × 16 channels = **240 SPI targets per chain**.
- Up to 7 whitelisted chains can share one I2C bus: **1,680 targets per shared I2C bus**.
- With the reference one-channel ATtiny412 per four-port hub: **15 hubs / 60 fan channels per chain** and **105 hubs / 420 fan channels per shared I2C bus**.

Those are addressing ceilings only, not validated fan-array capacities. Practical scale is limited by shared SPI and I2C transaction time, update cadence, cable capacitance, SPI signal integrity, selector-node VBUS current, host peripheral resources, and physical topology.

## 4. What must be added for fan control

I2SPI v3 does not define fan PWM registers, RPM targets, tach telemetry, command leases or timed commits. Those belong to the separate [fan-hub SPI application protocol](FAN_HUB_SPI_PROTOCOL.md).

The fan-hub SPI protocol defines:
- protocol identity, version, hub ID and capability flags;
- bounded per-channel RPM targets (the first endpoint does not accept remote phase offsets or profiles);
- request sequence, acknowledgement/status and CRC;
- telemetry for each fan: measured RPM/validity, commanded duty, controller state and faults;
- temperature/current fields only where a real sensor exists;
- finite command leases and safe stale/duplicate-command behavior; and
- scheduled apply times only after clock offset/uncertainty are known.

The Master Router must never send direct 1 kHz PWM writes. It sends supervisory setpoints and reads telemetry at a rate established by bus-budget measurements. Each fan hub performs the 1 kHz local loop and buffers its own tach-edge data.

### 4.1 SPI-slave response readiness is an open integration decision

The 64-byte application frame and separate zero-filled response poll are defined, but they do
not by themselves guarantee that an ESP32-S3 SPI slave has a response queued before the
router starts the poll transaction. The ESP-IDF SPI-slave driver is queue-based; the host
must follow a readiness contract rather than assume that a just-finished request has already
been processed.

The standard I2SPI cable uses all eight conductors (3V3, GND, SCK, MOSI, MISO, CS_STROBE,
CHAIN_SDA and CHAIN_SCL). **Do not add or assume a dedicated READY conductor** without
revising the harness specification.

Candidate to evaluate first: let the fan-hub ESP32-S3 also implement its I2SPI v3 I2C-slave
node role. It can then expose its application-response-ready state through the existing
IDENTIFY/status read, potentially using a newly specified status bit. This would avoid a new
cable conductor and may remove the separate selector MCU, while retaining an external
combinational CS gate for deterministic CS_STROBE timing. This is a candidate only: the I2SPI
status extension, node addressing, ESP-IDF I2C-slave ISR constraints, GPIO budget and
simultaneous I2C/SPI operation must be reviewed and tested before adoption.

Alternative: keep the separate selector MCU and add a local PCB-level READY link from the
fan-hub S3 to the selector, which then needs a specified way to report readiness to the
router. A revised cable with a dedicated READY signal is a last resort, not an implicit
change to I2SPI v3. Fixed-delay polling without a bounded/verified worst-case response time
is not an acceptable substitute for readiness.

## 5. Timing and synchronization

I2SPI v3's `CS_STROBE` is the active-low SPI transaction framing signal. It toggles during SPI data transfers and only the selected channel's chip-select follows it. It is **not** a shared fan synchronization pulse and must not be repurposed as one.

For the first I2SPI implementation, use timestamped request/response exchanges to estimate each hub's local-clock offset and uncertainty. Schedule future commands only when the reported uncertainty is within the configured budget. Measure asymmetry, bus contention, endpoint scheduling jitter and drift; do not assume software sync achieves sub-50 µs.

For tighter mechanical phase synchronization, provide a separate `FAN_SYNC` hardware edge captured by every fan hub. The standard 8P8C I2SPI v3 cable already allocates all eight conductors, so this requires an additional conductor/cable or a separately reviewed revised harness. Keep FAN_SYNC electrically independent from CS_STROBE.

## 6. Electrical boundary

I2SPI v3's reference 8P8C T568B straight-through cable carries:
1. 3.3 V selector-node VBUS;
2. GND;
3. SPI SCK;
4. SPI MOSI;
5. SPI MISO;
6. CS_STROBE;
7. CHAIN_SDA; and
8. CHAIN_SCL.

It is a low-current signal/control cable, not a fan-power cable. The specification requires host-side I2C pull-ups, source termination on SCK/MOSI/CS_STROBE, and measurement of the usable SPI clock. It recommends beginning at 4 MHz on cable; higher rates depend on actual cable and board measurements. The reference ATtiny412 node is about 5.4 mA in its sensor configuration, and the 32 AWG flat cable has a limited voltage-drop budget. Do not power fan hubs or motors from I2SPI VBUS, and do not route fan-motor return current through the I2SPI cable's single ground conductor.

The normative I2SPI spec states that no physical hardware behavior has yet been verified; its evidence is simulation, compilation and static checks. Follow its staged bring-up and scope the selector and CS behavior before production use.

## 7. QEMU and test strategy

The existing [qemu_esp32 I2SPI model/qtests](https://github.com/HelaFaye/qemu_esp32/blob/master/patches/espressif-qemu/0030-icm45686-spi-and-i2spi-chain-SlimeVR-s-IMUs-on-I2SPI.patch) cover the selection plane: one-hot arming, identity, power state, strobe framing, software-CS fallback, malformed frames, missing/mis-flashed nodes and SPI sensor transactions.

Extend that testbed with a generic fan-hub SPI endpoint model and qtests for:
- discovering two or more four-port hubs over one chain;
- correct one-hot MISO behavior and no simultaneous selection;
- valid/invalid protocol version, length and CRC;
- setpoint sequence and duplicate/stale request handling;
- telemetry validity and command lease expiry;
- local controller continuing after I2SPI disconnection; and
- scheduled-apply and clock-offset behavior.

The emulator's ICM-45686 model is not a fan-hub controller. QEMU selection success does not validate LEDC output timing, PCNT behavior, fan response, cable SI, phase lock or acoustic performance.

## 8. Hardware bring-up order

1. Validate the original I2SPI host/selector node pair with a short cable and no fan hubs.
2. Scope the I2C frames, 4 MHz SPI data and CS_STROBE-to-remote-CS propagation.
3. Connect one unpowered fan-hub SPI target; validate identity and MISO high-impedance behavior while deselected.
4. Add one powered four-port fan hub with its fan outputs still disabled; test versioned SPI request/response and telemetry.
5. Add the second hub and prove one-hot selection, local control autonomy and host-loss lease behavior.
6. Measure clock synchronization across both hubs; add the dedicated FAN_SYNC conductor if software timing cannot meet the phase budget.
7. Only then scale to longer chains, additional selector nodes or multiple chains.
