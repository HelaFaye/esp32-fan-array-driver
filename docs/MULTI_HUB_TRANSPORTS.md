# Multi-hub communication and power options

**Status:** architecture recorded; no inter-hub transport, router firmware or PoE hardware is implemented in the current V1 hub firmware.

## 1. Governing topology

The original full-size target is:
- one Master Router containing an ESP32-C5 (5 GHz Wi-Fi 6/UI/network processor) and ESP32-S3 (2.4 GHz ESP-NOW coordinator/master clock); and
- up to eight fan hubs, each ultimately managing eight fans (64 fans total).

The first milestone deliberately uses two four-port V1 hubs plus one S3 coordinator. This validates the difficult cross-hub clock/rotor-phase problem on eight fans before scaling to eight-port boards and a 64-fan array.

Each hub remains locally autonomous: Core 1 controls its own fan PWM, PCNT and tach timestamp feedback. No remote packet, router, USB host or I2SPI transaction is part of the local RPM/phase feedback loop.

## 2. Planned Master Router partition

| MCU | Planned role |
|---|---|
| ESP32-C5 | 5 GHz Wi-Fi 6 LAN, web UI, REST/WebSocket, MQTT telemetry, OTA/orchestration |
| ESP32-S3 | Master 64-bit microsecond timebase, 2.4 GHz ESP-NOW sync, hub commands and phase offsets, optional direct USB-C host |

The handoff specifies an S3↔C5 20 MHz SPI link (C5 master, S3 slave) with SCLK/MOSI/MISO/CS plus request and data-ready GPIOs. C5-to-S3 reset/boot straps are proposed for headless recovery/OTA. This dual-MCU router is future work; it is not part of the current SuperMini hub image.

## 3. Wireless: ESP-NOW is the primary planned real-time hub link

ESP-NOW on the ESP32-S3 2.4 GHz radio is the original plan's timing and command plane. Planned rules:
- keep radio and packet processing on Core 0;
- disable Wi-Fi power-save for this use case;
- use a controlled 2.4 GHz channel/bandwidth and a measured PHY configuration;
- receive and timestamp sync messages on Core 0, never inside the Core 1 PID/tach loop;
- schedule telemetry in per-hub time slots after a clock model is established.

The clock-distribution proposal is PTP-like and two-step: the master sends a follow-up timestamp derived from the previous TX completion callback; each hub timestamps reception; periodic round-robin delay request/response exchanges estimate path delay and offset. A low-bandwidth PI software PLL slews a local synchronized-time mapping rather than stepping the local clock. The handoff proposes 500 ms sync cadence and sub-50 µs inter-hub error as design targets, not measured results.

The handoff packet family is:
- `PKT_SYNC_FOLLOWUP` — sequence, master TX time, active profile;
- `PKT_DELAY_REQ` / `PKT_DELAY_RESP` — hub identity, sequence, send/receive time;
- `PKT_ARRAY_CMD` — mode, up to 64 target RPMs and phase offsets; and
- `PKT_HUB_TELEM` — per-port RPM, phase error, PWM, temperatures and lock state.

These packet types and the clock algorithm still need implementation, versioning, bounds checks, interoperability tests and radio measurement. The original proposal's broadcast path must not be treated as secure merely because a 32-bit array ID is present.

## 4. Pairing, isolation and security requirements

The original handoff explicitly calls out cross-talk between nearby arrays as a safety risk. The implementation plan therefore requires:
- a unique provisioned array ID, not a fixed public constant;
- authenticated pairing and per-hub credentials;
- ESP-NOW LMK encryption for unicast where supported;
- authenticated broadcast sync/command frames (for example a truncated HMAC-SHA256 tag derived from provisioned key material);
- monotonic sequence/replay protection, exact payload-length/version checks and CRC/error detection;
- a pairing window and safe unpaired state; and
- channel selection/coordination with measured RF conditions.

Unauthenticated packets must never update the clock PLL, target RPM, phase or operating mode. The simple broadcast prototype in the source handoff is not a deployable security design.

## 5. Wired option: I2SPI

I2SPI remains an alternate wired path for inter-hub or remote fan endpoint selection/control. The existing SlimeVR I2SPI v3 work and qemu_esp32 selection model are useful foundations, but I2SPI v3 does not define this project's fan command frames, timestamp semantics, target lease, timed commit or common clock.

A fan-hub I2SPI extension still needs:
- an explicit hub/node/channel address model;
- versioned command and telemetry frames;
- sequence, timeout/lease and stale-command behavior;
- an electrical bus design that accounts for fan power, motor switching noise, cable length and return current; and
- a way to align clocks (dedicated sync wire or measured network timing).

I2SPI must not be placed inside the fan's local real-time control loop.

## 6. PoE / Ethernet for larger fixed installations

PoE is an optional later infrastructure direction, not a built-in SuperMini feature. It would require an external Ethernet interface (for example SPI Ethernet), RJ45 magnetics, a compliant IEEE 802.3 Powered Device front end and suitable isolated power conversion.

Treat Ethernet/PoE as a transport and hub-electronics power option only. Fan motor power still needs its own engineered distribution path, connector, copper, overcurrent protection, ground return and thermal budget. A generic SPI Ethernet module is not automatically PoE-capable. The board pin/bus budget must also account for LEDC, PCNT, I2SPI, SPI Ethernet, USB, sensors and debug.

## 7. Failure semantics

1. Local fan control continues if the Master Router, host, Wi-Fi or I2SPI link disappears.
2. Remote commands are validated and applied only as bounded setpoint/profile changes.
3. Stale or expired commands cannot persist indefinitely; each hub returns to its local standalone policy.
4. Local thermal/fault limits override all remote speed, phase and acoustic requests.
5. A hub cannot use a remote tach measurement as a substitute for its own tach feedback.
6. Matching RPM targets does not establish rotor phase lock. A synchronized timebase and per-fan phase loop are both required.

The current firmware implements none of the ESP-NOW, PLL, C5↔S3 SPI, pairing/HMAC, I2SPI, Ethernet or PoE paths. Those remain explicit future milestones.
