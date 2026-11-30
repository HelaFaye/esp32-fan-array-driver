# System architecture

_Status: four-port firmware V1 integration in progress; I2SPI scale-out is the selected wired architecture, not yet implemented or hardware-validated._

## 1. Governing system target

The governing product target is a modular, deterministic 64-channel 4-pin PWM fan controller. The full-size proposal is a dual-MCU Master Router (ESP32-C5 + ESP32-S3) and modular fan hubs. The first hardware milestone is deliberately smaller: a four-port V1 hub. Two four-port hubs plus one Master Router provide an eight-fan testbed for I2SPI selection, fan-hub SPI transactions, clock synchronization and acoustic phase-stagger experiments before committing to eight-port hardware.

The current firmware work targets an **ESP32-S3 SuperMini-based four-port hub**. The SuperMini is a development/control module; the fan power, protection and signal-conditioning circuitry lives on a separate carrier PCB.

## 2. Functional partition

| Domain | MCU / core | Responsibilities |
|---|---|---|
| Fan-hub real-time control | ESP32-S3 Core 1 | Four independent LEDC PWM channels, four PCNT tach counters, falling-edge GPIO timestamp ISR, 1 kHz speed/phase controller, local fault state |
| Fan-hub protocol / housekeeping | ESP32-S3 Core 0 | Planned SPI-slave fan-hub protocol, command leases, local curves, USB-C CDC/WebHID parser, temperature polling and telemetry |
| Master wired expansion host | Master Router ESP32-S3 | I2SPI I2C-selection host, shared SPI master, master 64-bit timebase, hub discovery, scheduled setpoint distribution and telemetry collection |
| Master network/UI processor | Master Router ESP32-C5 | 5 GHz Wi-Fi 6 network/UI, REST/WebSocket/MQTT, OTA/orchestration; isolates network traffic from fan-hub real-time loops |

Only the fan-hub Core 1 local control path is implemented in the current firmware slice. The I2SPI host, hub SPI-slave protocol and dual-MCU Master Router remain future work.

## 3. Four-port V1 peripheral allocation

| Function | V1 allocation | Purpose |
|---|---|---|
| Fan PWM | LEDC low-speed timer 0–3 and channel 0–3; one independent timer/channel per fan | 25.0 kHz carrier, 10-bit duty resolution |
| Fan tach | PCNT unit 0–3, one per fan | Count falling tach edges; apply 1,000 ns default glitch filter |
| Rotor phase timestamp | GPIO negative-edge interrupt on each tach line | Timestamp accepted tach edges with the local microsecond timebase |
| Real-time loop | FreeRTOS task pinned to Core 1 | Nominal 1 kHz per-fan controller update |
| Hub-side protocol | Planned SPI slave on Core 0 | Receives bounded setpoint/profile updates and returns health/telemetry |
| Router-side protocol | Planned I2SPI host on Master Router S3 | Selects one fan-hub SPI target at a time |

The ESP32-S3 LEDC capability is four timers and eight channels; the four-port V1 uses one timer/channel pair per fan so the four carrier frequencies can later be changed independently for the optional motor-coil acoustic profile. ESP32-S3 has four PCNT units, permitting one counter per tach input. <Cite refs={["turn392984search0","turn327420search2"]} />

**Tach measurement uses two parallel hardware/software paths.** PCNT counts the falling edges and provides aggregate count diagnostics. The GPIO ISR timestamps individual falling edges for RPM interval and mechanical phase calculation. The control loop does not synthesize tach samples from its 1 kHz update tick. When the bounded event queue drops an entry, the ISR edge index still advances; the next received edge's index delta lets the controller account for the missing observations in its RPM interval estimate.

## 4. Speed and rotor-phase control

Each port has an independent controller state and target RPM. The V1 configuration assumes a common fan characterization profile (maximum/minimum stable RPM, pulses per revolution, startup/feed-forward/fallback duty and speed PI gains) for four identical fans, with per-port targets and startup delays. Mixed fan models need per-port characterization and configuration.

The portable controller implements:
- RPM from tach edge-index delta and elapsed microseconds;
- startup delay, startup boost, RPM qualification hold and timeout;
- normalized fixed-point PI speed control;
- conditional integral anti-windup and duty slew limiting;
- tach-loss timeout, startup-duty recovery and recovery qualification;
- control-task update-gap watchdog; and
- optional phase-error term that is enabled only with a blade count, target phase, RPM speed gate and non-zero calibrated phase gain.

The handoff notes that conventional four-pin PC fans commonly provide two tach pulses per revolution. That leaves a 180-degree mechanical ambiguity. For odd blade counts, requested offsets should be constrained to the specified half-pitch range, `0 ... 180° / blade_count`, so the selected target is meaningful under either tach edge. The firmware enforces this range when phase control is configured. Phase correction defaults disabled; the gain must be measured/tuned and must not be inferred from a blade count alone.

Local tach timestamps are not globally synchronized yet. Cross-hub mechanical phase alignment requires a shared master time model and/or a dedicated hardware synchronization edge. The current phase loop can only be treated as local-clock feedback until that work and physical timing measurements exist.

## 5. I2SPI scale-out topology

For larger **wired** arrays, I2SPI is the selected expansion plane. The reference protocol separates I2C target selection from SPI data:

1. The Master Router ESP32-S3 sends an I2C `ARM` frame naming one node/channel.
2. The I2SPI selector node makes only that target's SPI chip-select respond to the shared `CS_STROBE`.
3. The Master Router toggles `CS_STROBE` to frame the SPI transaction to the selected fan hub.
4. The selected four-port ESP32-S3 hub receives a fan-specific command or returns telemetry.
5. All other fan hubs remain deselected and must keep their SPI MISO output high-impedance.

**One I2SPI target represents one fan-hub MCU, not one fan PWM pin.** The target hub manages its own four fan ports. This preserves local control and avoids streaming tach samples or issuing per-millisecond PWM commands across the shared serial bus.

The reference v3 addressing limit is 15 node IDs × 16 gated channels = 240 SPI targets per chain. Up to seven whitelisted chains can share one I2C bus, subject to distinct chain addresses and distinct strobe pins. The reference ATtiny412 selector has one channel, so the initial one-channel-per-four-port-hub mapping is 15 hubs / 60 fan channels per chain and 105 hubs / 420 fan channels across seven chains on one shared I2C bus. Higher channel-count selector nodes can increase the target count per node, but no such fan-hub capacity is claimed until the node PCB and firmware are selected.

These figures are addressing-only ceilings. All targets on the host share an SPI data bus and the host's I2C selection bandwidth. Command/telemetry rate, cable capacitance, SPI clock, chain power, wiring, topology, and host processing determine practical scale. I2SPI v3's reference 200 Hz sensor workload is not a direct fan-control benchmark; the fan protocol will be low-rate supervisory traffic while RPM and phase control remain local.

The 8P8C I2SPI v3 pinout is a 3.3 V low-current signal cable, not a 12 V fan-power harness. Fan motor current and its return path must remain on separately engineered power wiring. The I2SPI selector-node supply must not be used as the fan-hub or fan-motor supply.

See [I2SPI integration](I2SPI_INTEGRATION.md) and the [fan-hub SPI protocol draft](FAN_HUB_SPI_PROTOCOL.md).

## 6. PWM and acoustic modes

The 25 kHz LEDC carrier is the first 4-pin fan-control mode. The carrier remains above the nominal human-audible band; actual fan compliance and acoustic behavior must be checked against the selected fan's datasheet and measured on the bench.

The original design has three separate noise-mitigation goals:
1. PWM switching carrier above the audible band.
2. Beat-frequency reduction by locking fan RPM targets.
3. Blade-pass tonal reduction through mechanical rotor-phase offsets.

These are not the same control variable. The 25 kHz PWM waveform is an electrical command; rotor phase is inferred from tach timestamps. A software phase schedule log is not proof that the rotor has reached its target phase, and equal RPM is not phase lock.

RPM dithering, aerodynamic MIDI, and motor-coil PWM audio are future profiles. The independent LEDC timer allocation preserves the possibility of per-fan carrier changes, but the audio features and their thermal/current safety interlocks are not implemented.

## 7. Four-port carrier electrical boundary

The reference V1 mapping in the original handoff is PWM GPIO4–7 and tach GPIO8–11. GPIO19/20 are reserved for native USB-C data. GPIO0 is the BOOT/strapping button candidate; GPIO1/2 are proposed for TMP102 I2C; GPIO48 is commonly routed to the onboard RGB LED. The exact SuperMini clone, flash/PSRAM package and exposed header wiring must be verified before locking the carrier PCB.

The 12 V fan rail is independent of the MCU logic rail. The proposed V1 signal conditioning is:
- fan tach open-collector output with a 10 kΩ pull-up to 3.3 V;
- 100 Ω series resistor and 1 nF filter at the MCU tach input;
- non-inverting open-drain PWM buffer (for example SN74LVC07A) between LEDC logic and fan Pin 4; and
- appropriate fan-port current protection and bulk/local decoupling.

Do not connect fan motor current to the SuperMini. Verify the exact fan tach output, PWM pull-up, buffer topology, inrush current and supply budget before power-on. The V1 USB-C PD proposal is a 12 V input rail with a separately regulated 3.3 V logic supply; PD negotiation and aggregate fan startup current require measurement.

## 8. Standalone operation and safety priority

Every fan hub remains an autonomous local cooling/safety domain. It continues its local controller when the I2SPI host, Master Router or supervisory PC disappears. The planned behavior is a finite command lease followed by a locally stored fan curve and local temperature/fault policy. This host-loss curve path is not implemented yet.

Safety priority remains:
1. hardware fan-power protection and independent fault response;
2. local temperature policy and validated RPM/duty envelope;
3. tach/stall detection and communications-loss behavior;
4. I2SPI/user RPM and phase requests; then
5. MIDI/acoustic requests.

A software fallback duty is not an independent hardware safety cutoff. Audio requests may not force a fan below a validated cooling minimum or outside its electrical/thermal limits.

## 9. Other transports

ESP-NOW is retained as an optional wireless management/coordination path for arrays where a wired harness is not practical, not as the default wired expansion fabric. It must not compete with I2SPI as a second uncontrolled writer: one configured authority owns each hub's command lease. I2SPI is the primary wired fan-hub selection/data path.

PoE/Ethernet remains a possible later fixed-installation option that needs external Ethernet and a standards-compliant PoE PD/power front end. It does not replace the local fan-power design.
