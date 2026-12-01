# Multi-hub communication and power architecture

**Status:** the local four-port fan controller is the baseline and wires its fans directly to the ESP32-S3 carrier. I2SPI/ATtiny selectors and the dual-MCU Master Router are optional remote-module expansion architecture, not required for local operation.

## 1. Governing topology

The product remains modular: four-port V1 fan hubs first, scaling to larger fan arrays by adding hubs rather than extending the local real-time loop.

The optional remote-module topology, if adopted, is:
- one Master Router containing an ESP32-C5 (5 GHz Wi-Fi 6/UI/network processor) and an ESP32-S3 (I2SPI host and master timebase);
- an I2SPI selection/data fabric from the Router S3 to remote SPI-capable fan-controller modules; and
- each remote module contains its own controller and locally connected fan ports. A bare four-pin fan is not an SPI endpoint.

Scaling beyond four fans does not itself require I2SPI: add another local fan-control hub or a larger direct-wired carrier as appropriate. Only if remote SPI-controller modules are selected does a two-module I2SPI chain become a useful transport test.

## 2. Master Router partition

| MCU | Planned role |
|---|---|
| ESP32-C5 | 5 GHz Wi-Fi 6 LAN, web UI, REST/WebSocket, MQTT telemetry, OTA/orchestration |
| ESP32-S3 | I2SPI I2C-selection master, shared SPI host, master 64-bit timebase, hub discovery, setpoint/profile distribution, telemetry collection and optional direct USB-C host |

The handoff's C5↔S3 link remains a 20 MHz SPI link (C5 master, S3 slave) with SCLK/MOSI/MISO/CS plus request/data-ready GPIOs. C5-to-S3 reset/boot straps remain a recovery/OTA proposal. Neither router MCU participates in the fan hubs' 1 kHz tach/PID loop.

## 3. I2SPI v3 selection plane

The optional expansion plane reuses the [I2SPI v3 reference specification](https://github.com/HelaFaye/SlimeVR-Tracker-ESP/blob/main/docs/I2SPI.md), not a new addressing protocol.

The reference design uses:
- one shared I2C address per chain;
- an exact three-byte I2C selection/configuration frame;
- target byte `(node_id << 4) | channel`;
- node IDs 1–15 and channels 0–15;
- one-hot selection; and
- shared SPI SCK/MOSI/MISO with CS framed by the `CS_STROBE` line.

The reference maximum is 240 selected SPI targets per chain (15 × 16), and up to seven whitelisted chain addresses may share one I2C bus. These are optional protocol address limits, **not a supported fan-count claim**. With one-channel ATtiny412 selectors, this would mean up to 15 remote controller modules per chain. If each module locally controlled four fans, that would correspond to an addressing ceiling of 60 local fan ports per chain—not 60 direct fan endpoints. Higher-channel selector MCUs or external gates can increase remote SPI endpoints per node, subject to board design.

Several chains sharing one I2C bus require distinct whitelisted addresses and distinct `CS_STROBE` pins. The host must enforce one-hot selection across all chains on that bus. Separate I2C pin sets create independent chains, but still need separate SPI/strobe routing and a measured host/resource budget.

## 4. Fan-hub endpoint and local feedback

**In the optional remote-module topology, one selected I2SPI channel maps to one SPI-capable fan-controller module.** That module's own MCU runs the local PWM/tach control for the fans attached to it. The ATtiny selector only gates chip select; it does not drive a fan.

A remote SPI-controller endpoint, if this optional path is adopted, must:
- implement an ESP32-S3 SPI-slave interface;
- keep MISO high-impedance while its chip-select is inactive;
- expose a versioned fan-hub application protocol;
- accept only bounded RPM/profile/phase requests, never raw PWM edge streams;
- return an identity/capability block and lower-rate telemetry; and
- maintain its own local tach feedback, 1 kHz controller, thermal/fault policy and communications-loss behavior.

A remote module's local controller does not depend on I2SPI polling. High-rate tach timestamps and its inner speed/phase loop remain local. I2SPI is only a supervisory command/telemetry plane, not a remote PWM generator.

### Fan-hub SPI application protocol

I2SPI v3 defines selection only. It does **not** define fan PWM registers, RPM targets, tach telemetry, command leases, scheduled commits or a shared clock. Those are specified separately in [FAN_HUB_SPI_PROTOCOL.md](FAN_HUB_SPI_PROTOCOL.md).

The fan protocol must include identity/capability discovery, protocol version, sequence numbers, request/response status, payload length, CRC, bounded setpoints, telemetry validity, fault state and a finite command lease. Duplicate, stale, malformed or out-of-range requests must not change fan-control state.

## 5. Practical capacity and bus limits

The protocol address ceiling is not the practical system ceiling. The reference I2SPI specification identifies the limiting factors:

1. **Bus time:** all selected targets on a host share one SPI data bus and the host's I2C selection bandwidth. At the reference 400 kHz I2C setting an ARM frame is about 95 µs; the reference sensor workload reaches its practical limit long before all 240 targets are polled at high rate. Remote fan-controller modules would send low-rate setpoints and telemetry while running their own high-rate local control, so the sensor example cannot be reused as a fan-array capacity benchmark. We must benchmark the actual command/telemetry frame sizes, number of hubs and update cadence.
2. **I2C capacitance:** more nodes and cable increase line capacitance. A full 15-node chain needs stronger pull-ups than the short-chain default; long chains may need lower I2C rate, an active buffer or shorter chains.
3. **SPI signal integrity:** the reference recommends starting at 4 MHz on cable and measuring before increasing. 8–12 MHz is an expectation for short runs, not a guaranteed rate. All fan hubs share the selected SPI bus.
4. **Selector-node power:** the I2SPI 3.3 V VBUS powers low-current selector nodes, not fan hubs or fan motors. A 32 AWG flat chain has a constrained current/voltage-drop budget; specify cable gauge/length and selector-node population.
5. **Fan power:** each hub has a separately designed fan supply, protection, copper, connectors and return path. Fan motor current must never flow through the I2SPI VBUS or its single GND conductor.

The optional fabric's flat 8P8C cable is T568B straight-through. It uses 3.3 V VBUS, GND, SCK, MOSI, MISO, CS_STROBE, SDA and SCL; no pin is available for fan power. The reference design requires 33–47 Ω source termination on SCK/MOSI/CS_STROBE, host-side I2C pull-ups and no hot-plug. The normative specification currently says I2SPI is proven in simulation and compilation, **not yet proven on physical hardware**. We must complete its staged hardware bring-up before treating the bus as production-ready.

## 6. Clock and mechanical phase synchronization

I2SPI v3 does not distribute a master clock or guarantee simultaneous timed application. Its `CS_STROBE` is SPI chip-select framing; it toggles during SPI transactions and **must not be reused as a fan-array synchronization pulse**.

The fan system therefore needs one of two clock mechanisms:
- **Initial software clock discipline:** timestamped request/response exchanges over the selected SPI endpoints estimate each hub's local-clock offset and uncertainty. The Master Router maintains a synchronized-time mapping and sends future apply times. This must be measured for round-trip asymmetry, scheduling jitter, offset drift and bus contention; it is not assumed to meet the sub-50 µs goal.
- **Precision option:** a separate, dedicated `FAN_SYNC` hardware edge routed to every hub, captured by hardware on each hub. This is not part of the standard 8-conductor I2SPI v3 pinout, so it requires an additional conductor/cable or a revised, separately reviewed harness. It must remain electrically distinct from `CS_STROBE`.

Use the dedicated sync edge when software timing measurements cannot meet the acoustic phase budget. The current fan phase controller uses local timestamps only; cross-hub phase lock remains future work.

## 7. Wireless and power alternatives

ESP-NOW is an optional wireless management/coordination transport. I2SPI is an optional wired transport for remote SPI-controller modules. A remote controller must have a single command authority/lease at a time; wireless messages must not race wired commands. Any wireless deployment still needs authenticated pairing, per-hub credentials, replay protection and measured timing bounds.

PoE/Ethernet is a later fixed-installation option requiring external Ethernet, magnetics, a standards-compliant IEEE 802.3 Powered Device interface and suitable power conversion. PoE powers hub electronics only unless a separate fan-power distribution design is engineered. A generic SPI Ethernet module is not automatically PoE-capable.

## 8. Failure semantics

1. Direct-wired local fan control continues without a Master Router, I2SPI chain, C5, USB host or wireless link. A remote module also retains local fan control if its supervisory connection disappears.
2. A hub accepts only validated, versioned, bounded commands with a finite lease.
3. When the lease expires, the hub returns to its locally stored standalone cooling policy; it does not stop the fans or wait for the router.
4. Local thermal/fault limits override all remote speed, phase and acoustic requests.
5. A hub never substitutes remote tach data for its own tach feedback.
6. Matching RPM targets does not establish rotor phase lock; cross-hub acoustic control requires measured clock alignment and the per-fan phase loop.
