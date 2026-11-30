# System architecture

_Status: firmware V1 integration in progress; hardware and acoustic claims remain unvalidated._

## 1. Governing system target

The governing product target is a modular, deterministic 64-channel 4-pin PWM fan controller. The full topology in the original handoff is one dual-MCU Master Router (ESP32-C5 + ESP32-S3) and eight ESP32-S3 fan hubs, each with eight channels. The recommended first hardware milestone is deliberately smaller: a four-port V1 hub. Two four-port hubs plus one Master Router provide an eight-fan testbed for wireless clock alignment and acoustic phase-stagger experiments before the eight-port high-current design.

The current firmware work targets an **ESP32-S3 SuperMini-based four-port hub**. The SuperMini is a development/control module; the fan power, protection and signal-conditioning circuitry lives on a separate carrier PCB.

## 2. Functional partition

| Domain | MCU / core | Responsibilities |
|---|---|---|
| Hub real-time control | ESP32-S3 Core 1 | Four independent LEDC PWM channels, four PCNT tach counters, falling-edge GPIO timestamp ISR, 1 kHz speed/phase controller, local fault state |
| Hub protocol / housekeeping | ESP32-S3 Core 0 | Planned ESP-NOW, clock PLL, USB-C CDC/WebHID parser, local NVS curves, temperature polling, telemetry |
| Master real-time coordinator | Master Router ESP32-S3 | Master 64-bit microsecond clock, two-step ESP-NOW sync, setpoint/phase distribution, optional direct USB host interface |
| Master network/UI processor | Master Router ESP32-C5 | 5 GHz Wi-Fi 6 network/UI, REST/WebSocket/MQTT, OTA/orchestration; isolates network traffic from hub real-time loops |

Only the hub Core 1 control path is implemented in the current firmware slice. Core 0 ESP-NOW/USB/sensor tasks and the two-MCU Master Router remain planned.

## 3. Four-port V1 peripheral allocation

| Function | V1 allocation | Purpose |
|---|---|---|
| Fan PWM | LEDC low-speed timer 0–3 and channel 0–3; one independent timer/channel per fan | 25.0 kHz carrier, 10-bit duty resolution |
| Fan tach | PCNT unit 0–3, one per fan | Count falling tach edges; apply 1,000 ns default glitch filter |
| Rotor phase timestamp | GPIO negative-edge interrupt on each tach line | Timestamp accepted tach edges with the local microsecond timebase |
| Real-time loop | FreeRTOS task pinned to Core 1 | Nominal 1 kHz per-fan controller update |
| Host / radio / sensors | Reserved for Core 0 | No network or host work belongs in the Core 1 control loop |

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

The handoff notes that conventional four-pin PC fans commonly provide two tach pulses per revolution. That leaves a 180-degree mechanical ambiguity. For odd blade counts, requested offsets should be constrained to the specified half-pitch range, (0 ldots 180^circ/N_{blades}), so the selected target is meaningful under either tach edge. The firmware enforces this range when phase control is configured. Phase correction defaults disabled; the gain must be measured/tuned and must not be inferred from a blade count alone.

Local tach timestamps are not globally synchronized yet. Cross-hub mechanical phase alignment requires the planned Core 0 software PLL and Master Router clock distribution. The current phase loop can only be treated as local-clock feedback until that work and physical timing measurements exist.

## 5. PWM and acoustic modes

The 25 kHz LEDC carrier is the first 4-pin fan-control mode. The carrier remains above the nominal human-audible band; actual fan compliance and acoustic behavior must be checked against the selected fan's datasheet and measured on the bench.

The original design has three separate noise-mitigation goals:
1. PWM switching carrier above the audible band.
2. Beat-frequency reduction by locking fan RPM targets.
3. Blade-pass tonal reduction through mechanical rotor-phase offsets.

These are not the same control variable. The 25 kHz PWM waveform is an electrical command; rotor phase is inferred from tach timestamps. A software phase schedule log is not proof that the rotor has reached its target phase, and equal RPM is not phase lock.

RPM dithering, aerodynamic MIDI, and motor-coil PWM audio are future profiles. The independent LEDC timer allocation preserves the possibility of per-fan carrier changes, but the audio features and their thermal/current safety interlocks are not implemented.

## 6. Four-port carrier electrical boundary

The reference V1 mapping in the original handoff is PWM GPIO4–7 and tach GPIO8–11. GPIO19/20 are reserved for native USB-C data. GPIO0 is the BOOT/strapping button candidate; GPIO1/2 are proposed for TMP102 I2C; GPIO48 is commonly routed to the onboard RGB LED. The exact SuperMini clone, flash/PSRAM package and exposed header wiring must be verified before locking the carrier PCB.

The 12 V fan rail is independent of the MCU logic rail. The proposed V1 signal conditioning is:
- fan tach open-collector output with a 10 kΩ pull-up to 3.3 V;
- 100 Ω series resistor and 1 nF filter at the MCU tach input;
- non-inverting open-drain PWM buffer (for example SN74LVC07A) between LEDC logic and fan Pin 4; and
- appropriate fan-port current protection and bulk/local decoupling.

Do not connect fan motor current to the SuperMini. Verify the exact fan tach output, PWM pull-up, buffer topology, inrush current and supply budget before power-on. The V1 USB-C PD proposal is a 12 V input rail with a separately regulated 3.3 V logic supply; PD negotiation and aggregate fan startup current require measurement.

## 7. Standalone operation and safety priority

The final hub is intended to keep local fan control operating when the Master Router or host is offline. The planned behavior is local NVS fan curves and temperature inputs (TMP102 plus external NTCs), with a communications-loss timeout returning to standalone curve control. This is not implemented in the current firmware increment.

Safety priority remains:
1. hardware fan-power protection and independent fault response;
2. local temperature policy and validated RPM/duty envelope;
3. tach/stall detection and communications-loss behavior;
4. user RPM and phase requests; then
5. MIDI/acoustic requests.

A software fallback duty is not an independent hardware safety cutoff. Audio requests may not force a fan below a validated cooling minimum or outside its electrical/thermal limits.

## 8. Inter-hub communications

The planned wireless plane is ESP-NOW on the hubs' ESP32-S3 2.4 GHz radios. The Master Router's ESP32-C5 owns 5 GHz Wi-Fi 6 networking and UI; it bridges configuration/telemetry to the S3 coordinator over a 20 MHz SPI link and request/data-ready GPIOs. I2SPI remains an optional wired selection/data path; a project-specific hub command, lease and clock protocol is still required. PoE is a possible later fixed-installation option that needs external Ethernet and a standards-compliant PoE PD/power front end.

See [MULTI_HUB_TRANSPORTS.md](MULTI_HUB_TRANSPORTS.md) for packet, clock, security and transport milestones.
