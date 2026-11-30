# Multi-hub communication and power options

**Status:** architecture options; no inter-hub transport or PoE hardware is implemented.

## Invariant

Each ESP32-S3 SuperMini hub is an autonomous local cooling/control domain for its four fans. It owns PWM generation, tach capture, RPM control, tach timeout handling and the configured local fallback. An external host, another hub, Wi-Fi, I2SPI or Ethernet is never required for a hub to maintain local fan control.

Inter-hub messages carry supervisory intent and telemetry: target RPM, permitted operating envelope, health, fault summary, configuration revision, sequence number, expiry/lease and (for synchronized playback) clock/timeline information. They do not stream raw PWM edges or substitute remote tach data for local feedback.

## Transport options

| Option | Role | Advantages | Constraints / status |
|---|---|---|---|
| Wi-Fi / ESP-NOW | Initial wireless hub-to-hub control and telemetry candidate | Radio is built into ESP32-S3; no add-on radio is needed | Packet loss, latency, channel congestion, authentication, replay protection and clock offset must be modelled. Candidate only. |
| Wi-Fi LAN (UDP/TCP) | Managed multi-hub network | Standard IP routing and straightforward desktop integration | AP/router dependency; not a deterministic real-time bus. Candidate only. |
| I2SPI-based wired link | Wired selector/data path between hubs or fan endpoints | Existing SlimeVR I2SPI v3 work and qemu_esp32 model provide a reference selection plane | I2SPI v3 does not itself define fan-hub commands, timestamping, watchdog leases or synchronized commit semantics. A project-specific protocol extension and electrical review are required. |
| Ethernet over SPI + PoE | Larger installations and fixed infrastructure | Wired network and hub power can share one cable | External SPI Ethernet, RJ45 magnetics and an IEEE 802.3 Powered Device/power-conversion front end are required. Not native SuperMini capability; not implemented. |

## PoE feasibility on ESP32-S3 SuperMini

ESP32-S3 has no integrated Ethernet MAC. ESP-IDF supports external SPI Ethernet devices, including W5500, DM9051 and KSZ8851SNL configurations. Ethernet is therefore feasible with a carrier-board/module, but it is not a direct pin-only feature of the SuperMini.

A PoE hub would need a compatible SPI Ethernet controller/module, network magnetics/RJ45, a standards-compliant PoE Powered Device interface and suitable isolated power conversion. PoE should power the hub electronics and low-power accessories; fan motor power should use a separately engineered power distribution path with its own current, wiring, protection and thermal budget. An ordinary W5500 SPI module is not automatically a PoE module.

The SPI Ethernet interface also consumes SPI signals and chip-select/interrupt resources. If I2SPI is used on the same hub, pin and bus sharing must be designed explicitly; a separate SPI host or carefully arbitrated bus may be preferable. No bus assignment is frozen in this revision.

## Timing and failure semantics

1. Local fan controllers use the hub's monotonic timebase and tach capture; inter-hub latency is outside that loop.
2. A hub accepts only validated, versioned messages with a sequence number and finite lease/expiry.
3. Duplicate, stale, malformed or unauthenticated commands must not mutate control state.
4. Loss of a peer or supervisory host expires remote targets and falls back to a locally configured policy; it must not stop local cooling.
5. Cross-hub phase/audio synchronization requires an explicit clock-sync protocol with measured offset, drift, jitter and packet-loss bounds. Matching RPM does not synchronize rotor phase.
6. Safety limits and local thermal/fault overrides always outrank remote commands and acoustic playback.

The current firmware increment does not implement Wi-Fi, ESP-NOW, I2SPI inter-hub messages, Ethernet, PoE, clock synchronization or an authenticated command layer. Those remain separate milestones.
