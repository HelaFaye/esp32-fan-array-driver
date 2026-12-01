# Optional I2SPI integration for remote fan-controller modules

_Status: optional architecture reference. The directly wired four-port fan hub does not need I2SPI or an ATtiny412 selector. This document applies only if remote SPI-capable fan-controller modules are chosen._

## 1. Architecture decision

Use I2SPI only if a shared selection/data fabric is useful for remote SPI-capable fan-controller modules. It is not a prerequisite for scaling the number of fans: each direct-wired hub can control its own local fan ports.

- The Master Router ESP32-S3 is the I2SPI host: I2C master for selection, SPI master for fan-hub data.
- Each remote fan-controller module is one SPI peripheral target and contains its own local fan-control electronics.
- If the selected remote module uses the I2SPI fabric, a separate selector node gates its active-low SPI chip-select.
- The module receives bounded setpoint/profile requests and returns telemetry; its own local controller remains responsible for fan PWM, tach feedback and safety.
- The Master Router ESP32-C5 remains the UI/network processor. ESP-NOW is an optional wireless alternative, not the default wired expansion path.

The four-port V1 hub is a standalone direct-wired controller. I2SPI is an optional transport layer between a Master Router and remote SPI-capable controller modules; the selector does not connect directly to a bare PWM fan.

## 2. What is reused unchanged from I2SPI v3

The [normative I2SPI v3 specification](https://github.com/HelaFaye/SlimeVR-Tracker-ESP/blob/main/docs/I2SPI.md) defines selection separately from data:

- one shared 7-bit I2C address per chain;
- exact three-byte I2C frames: opcode, target, value;
- target byte `(node_id << 4) | channel`;
- node IDs 1–15 and channels 0–15;
- one-hot arming;
- a shared SPI SCK/MOSI/MISO bus; and
- `CS_STROBE` to frame the selected target's chip-select in hardware.

The selector MCU does not carry fan data and does not perform fan control. If this optional topology is used, SPI data goes directly between the Router and the selected remote fan-controller module.

## 3. Optional remote-controller target mapping

One selected target represents **one SPI-capable fan-controller module**, not one raw fan. Each module must provide the local PWM/tach interfaces and fan-control logic for its attached fans. The base four-port hub remains directly wired and does not appear on this bus unless it is deliberately built as a remote SPI endpoint.

| I2SPI target | Optional SPI endpoint | Local fan ports |
|---|---|---:|
| node 1 / channel 0 | remote fan-controller module 1 | implementation-defined |
| node 2 / channel 0 | remote fan-controller module 2 | implementation-defined |
| ... | ... | ... |
| node 15 / channel 0 | remote fan-controller module 15 | implementation-defined |

The reference ATtiny412 selector has one gated channel, so it maps to one remote SPI endpoint. Higher-channel selector MCUs or external gates can serve more than one SPI endpoint per node, but require separate hardware review. A remote endpoint's MCU must implement SPI-slave mode and must not drive MISO while deselected. If its SPI peripheral does not guarantee high-impedance behavior, add a reviewed tri-state buffer.

Addressing ceilings:
- I2SPI v3: 15 nodes × 16 channels = **240 SPI targets per chain**.
- Up to 7 whitelisted chains can share one I2C bus: **1,680 targets per shared I2C bus**.
- If each remote endpoint happens to control four local fan ports, the addressing-only ceiling would be 15 such modules / 60 local ports per chain and 105 modules / 420 ports across seven chains. This is not a capacity or product configuration claim.

Those are addressing ceilings only, not validated fan-array capacities. Practical scale is limited by shared SPI and I2C transaction time, update cadence, cable capacitance, SPI signal integrity, selector-node VBUS current, host peripheral resources, and physical topology.

## 4. What must be added for fan control

I2SPI v3 does not define fan PWM registers, RPM targets, tach telemetry, command leases or timed commits. Those belong to the separate [fan-hub SPI application protocol](FAN_HUB_SPI_PROTOCOL.md).

For an optional remote fan-controller endpoint, the application protocol defines:
- protocol identity, version, hub ID and capability flags;
- bounded per-channel RPM targets (the first endpoint does not accept remote phase offsets or profiles);
- request sequence, acknowledgement/status and CRC;
- telemetry for each fan: measured RPM/validity, commanded duty, controller state and faults;
- temperature/current fields only where a real sensor exists;
- finite command leases and safe stale/duplicate-command behavior; and
- scheduled apply times only after clock offset/uncertainty are known.

The Master Router must never send direct 1 kHz PWM writes. It sends supervisory setpoints and reads telemetry at a rate established by bus-budget measurements. Each remote controller module performs its own local loop and buffers its own tach-edge data.

### 4.1 Optional remote-module response-readiness design

If remote SPI-capable fan-controller modules are selected, retain one external I2SPI selector MCU per remote SPI target and add a local PCB-level `SPI_READY` signal. This is optional expansion hardware, not part of the directly wired four-port V1 hub. The selector only gates the remote module's SPI chip-select and reports whether its SPI-slave transaction is queued; it does not control fan PWM or tach.

This keeps the existing I2SPI v3 selection plane and its external hardware chip-select gate. It avoids putting selector-frame handling and chip-select state changes into the fan-hub's Core 0 I2C interrupt path. The shared RJ45 harness remains unchanged.

**Local signal and selector status**

- The optional remote controller's S3 provides one 3.3 V `SPI_READY` output connected by a local PCB trace to its ATtiny412 selector's PA3 input (physical package pin 7). This is not an RJ45 conductor and is not routed between modules.
- In the generic ATtiny412 reference node, PA3 is `PinSensorPower`, used to drive a sensor-rail pass FET. The remote controller module has its own fan-power design; its selector variant must remove the sensor-power output/FET function and use PA3 only as `SPI_READY`. Do not connect the generic sensor-power FET to this net or reuse the generic sensor-node binary unchanged.
- Preserve the ATtiny412 reference functions on PA1/PA2 (I2C), PA6 (CS_STROBE input), PA7 (hardware-gated chip-select output) and PA0 (UPDI). The existing external combinational gate remains `CS = CS_STROBE OR ARMED_N`; the selector MCU does not bit-bang SPI chip select.
- The READY net must fail low (not ready) while either MCU is reset or unpowered. Provide a hardware pull-down at the selector input, and initialize the S3 output low before starting the SPI peripheral. Final pull-down value, series protection and power-sequencing details belong in the reviewed carrier/selector schematic.
- Extend the four-byte I2SPI identity status byte for this optional remote-controller selector variant: bit 4 = `SPI_TRANSACTION_READY`; bit 5 = `SPI_READY_SUPPORTED`. The selector sets bit 5 to advertise this extension and samples PA3 during the I2C identity read to report bit 4. The identity block, cable and three-byte selection frame remain unchanged. Generic sensor selector nodes leave these remote-controller-specific bits clear.
- The router must fail closed for a fan-hub target whose identity status lacks `SPI_READY_SUPPORTED`; it must not silently fall back to an assumed delay.

`SPI_TRANSACTION_READY` means that exactly one complete 64-byte SPI-slave transaction descriptor has been accepted by the ESP-IDF driver queue and the next transaction may be clocked. The router's two-phase application state determines what that transaction is for: an initial request descriptor before a request, or the prepared response descriptor while a request is outstanding. The bit is not a statement that the fan controller is running, that the hub is thermally safe, or that arbitrary additional SPI transactions may be pipelined.

**Required exchange**

1. On boot, the hub holds `SPI_READY` low, initializes the SPI-slave peripheral and queues its first receive descriptor. Only after queue success does it assert `SPI_READY`.
2. The router sends one 64-byte application request with CS_STROBE framing, then deasserts CS. The SPI completion callback lowers READY immediately; it performs only bounded ISR-safe signaling. A single Core 0 transport task owns `spi_slave_get_trans_result`, endpoint dispatch and all subsequent queue operations.
3. The transport task validates/processes the request, prepares the complete response in a private buffer, queues that response descriptor, and only then raises READY. No partially written response is exposed.
4. The router reads the selected node's four-byte I2SPI identity block (`IDENTIFY` followed by read). If READY is low, it keeps CS_STROBE high and repeats the status read according to its scheduler/deadline policy. When READY is high, the outstanding-request state tells it to send the separate all-zero 64-byte poll and receive the queued response.
5. After the response poll completes, READY goes low in the completion path. The transport task re-arms a receive descriptor and raises READY only after that descriptor is queued. The router checks READY again before issuing the next request.
6. Only one application request may be outstanding per remote module. The router validates response magic, version, kind, opcode, sequence, length and CRC. A missing/invalid response is a transport failure; it is never accepted as telemetry.

The one-slot queue and READY level replace a guessed fixed turnaround delay. The implementation must prove the queue/ISR handoff, status transitions and timeout/retry behavior in qtests before hardware use. The S3 GPIO number remains deliberately unassigned until the exact SuperMini manufacturer/revision and carrier continuity are known.

An integrated-S3 I2C-slave selector is another optional design alternative, not part of direct-wired V1. Revisit it only with a verified board pin budget and measured concurrent I2C-target/SPI-slave behavior; it must preserve the external hardware CS gate and must not interfere with local fan control.

## 5. Timing and synchronization

I2SPI v3's `CS_STROBE` is the active-low SPI transaction framing signal. It toggles during SPI data transfers and only the selected channel's chip-select follows it. It is **not** a shared fan synchronization pulse and must not be repurposed as one.

If the optional remote-module I2SPI transport is implemented, use timestamped request/response exchanges to estimate each module's local-clock offset and uncertainty. Schedule future commands only when the reported uncertainty is within the configured budget. Measure asymmetry, bus contention, endpoint scheduling jitter and drift; do not assume software sync achieves sub-50 µs.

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

The existing [qemu_esp32 I2SPI model/qtests](https://github.com/HelaFaye/qemu_esp32/blob/master/patches/espressif-qemu/0030-icm45686-spi-and-i2spi-chain-SlimeVR-s-IMUs-on-I2SPI.patch) cover the optional selection plane: one-hot arming, identity, power state, strobe framing, software-CS fallback, malformed frames, missing/mis-flashed nodes and SPI sensor transactions. They are not needed for direct fan PWM/tach wiring.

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

1. Validate the direct-wired four-port hub independently; no ATtiny selector is involved.
2. Only if remote SPI-controller modules are selected, validate one I2SPI host/selector pair with a short cable.
3. Scope the optional I2C frames, SPI data and CS_STROBE-to-remote-CS propagation.
4. Connect one unpowered remote SPI controller module; validate identity and MISO high-impedance behavior while deselected.
5. Add one powered remote module and prove versioned request/response, local fan control autonomy and host-loss lease behavior.
6. Add further modules only after measuring bus utilization, timing and power.
