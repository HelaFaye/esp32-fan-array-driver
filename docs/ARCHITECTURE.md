# System architecture

_Status: four-port direct-wired firmware V1 integration in progress; I2SPI/ATtiny selection is an optional remote-module expansion path, not required for local fan control._

## 1. Governing system target

The governing product target is a modular, deterministic 64-channel 4-pin PWM fan controller. The first hardware milestone is one four-port hub whose fans are wired directly to its local ESP32-S3 carrier. Scale beyond four fans by adding further local fan-control capacity. A dual-MCU Master Router (ESP32-C5 + ESP32-S3) and I2SPI selector fabric remain optional architecture for remote SPI-controller modules, not a requirement for the first hub.

The current firmware work targets an **ESP32-S3 SuperMini-based four-port hub**. The SuperMini is a development/control module; the fan power, protection and signal-conditioning circuitry lives on a separate carrier PCB.

## 2. Functional partition

| Domain | MCU / core | Responsibilities |
|---|---|---|
| Fan-hub real-time control | ESP32-S3 Core 1 | Four independent LEDC PWM channels, four PCNT tach counters, falling-edge GPIO timestamp ISR, 1 kHz speed/phase controller, local fault state |
| Fan-hub protocol / housekeeping | ESP32-S3 Core 0 | Local curves, USB command interface, temperature polling and telemetry; optional SPI-slave protocol and leases only if remote-module networking is adopted |
| Optional remote-module host | Master Router ESP32-S3 | If adopted: I2SPI I2C-selection host, shared SPI master, supervisory timebase, remote-module discovery, setpoint distribution and telemetry collection |
| Master network/UI processor | Master Router ESP32-C5 | 5 GHz Wi-Fi 6 network/UI, REST/WebSocket/MQTT, OTA/orchestration; isolates network traffic from fan-hub real-time loops |

The direct-wired fan-hub Core 1 control path is the base implementation. The I2SPI host, remote-module SPI-slave protocol and dual-MCU Master Router are optional future expansion work.

## 3. Four-port V1 peripheral allocation

| Function | V1 allocation | Purpose |
|---|---|---|
| Fan PWM | LEDC low-speed timer 0–3 and channel 0–3; one independent timer/channel per fan | 25.0 kHz carrier, 10-bit duty resolution |
| Fan tach | PCNT unit 0–3, one per fan | Count falling tach edges; apply 1,000 ns default glitch filter |
| Rotor phase timestamp | GPIO negative-edge interrupt on each tach line | Timestamp accepted tach edges with the local microsecond timebase |
| Real-time loop | FreeRTOS task pinned to Core 1 | Nominal 1 kHz per-fan controller update |
| Hub-side protocol | Planned SPI slave on Core 0 | Receives bounded setpoint/profile updates and returns health/telemetry |
| Router-side protocol | Planned I2SPI host on Master Router S3 | Selects one fan-hub SPI target at a time |

The ESP32-S3 LEDC peripheral provides four timers and eight channels; the four-port V1 uses one timer/channel pair per fan so the four carrier frequencies can later be changed independently for the optional motor-coil acoustic profile. ESP32-S3 also provides four independent PCNT units, permitting one counter per tach input. See Espressif's [ESP-IDF v5.5 LEDC documentation](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/api-reference/peripherals/ledc.html) and [ESP32-S3 datasheet, PCNT section](https://documentation.espressif.com/esp32_s3_datasheet_en.pdf#page=58).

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

## 5. Optional I2SPI topology for remote controller modules

I2SPI is not required for the directly wired four-port hub. It is an optional expansion plane if remote SPI-capable fan-controller modules are selected. The ATtiny selector selects a remote SPI endpoint; it does not directly drive a raw four-pin fan. Such a remote endpoint still needs its own fan-control electronics. The reference protocol separates I2C target selection from SPI data:

1. The Master Router ESP32-S3 sends an I2C `ARM` frame naming one node/channel.
2. The I2SPI selector node makes only that target's SPI chip-select respond to the shared `CS_STROBE`.
3. The Master Router toggles `CS_STROBE` to frame the SPI transaction to the selected fan hub.
4. The selected four-port ESP32-S3 hub receives a fan-specific command or returns telemetry.
5. All other fan hubs remain deselected and must keep their SPI MISO output high-impedance.

**When this optional fabric is used, one I2SPI target represents one remote fan-controller MCU, not one bare fan or PWM pin.** That module manages its locally connected fans. This preserves local control and avoids streaming tach samples or issuing per-millisecond PWM commands across the shared serial bus.

These are optional fabric addressing limits, not fan-count requirements or demonstrated capacities. The reference v3 limit is 15 node IDs × 16 gated channels = 240 SPI targets per chain. With one-channel ATtiny412 selectors and one four-fan controller per target, the addressing ceiling would be 15 remote modules / 60 locally controlled fans per chain. Higher-channel selector nodes can change the mapping, but require separate hardware and firmware.

These figures are addressing-only ceilings. All targets on the host share an SPI data bus and the host's I2C selection bandwidth. Command/telemetry rate, cable capacitance, SPI clock, chain power, wiring, topology, and host processing determine practical scale. I2SPI v3's reference 200 Hz sensor workload is not a direct fan-control benchmark; the fan protocol will be low-rate supervisory traffic while RPM and phase control remain local.

If I2SPI is adopted, its 8P8C v3 pinout is a 3.3 V low-current signal cable, not a 12 V fan-power harness. Fan motor current and its return path remain on separately engineered power wiring. The selector-node supply must not be used as the fan-hub or fan-motor supply.

See [I2SPI integration](I2SPI_INTEGRATION.md) and the [fan-hub SPI protocol draft](FAN_HUB_SPI_PROTOCOL.md).

## 6. PWM and acoustic modes

The V1 four-wire fan control signal uses a 25 kHz PWM carrier. Its duty command controls fan speed; it is not a sample-rate audio output. Keep the carrier in the validated fan specification range. Do not modulate the carrier to attempt WAV playback.

The intended acoustic audio mode uses the fans as the sound sources. Its first pitch mechanism is the blade-pass tone:
\[
f_{BPF}=\frac{B\times RPM}{60},\qquad RPM_{target}=\frac{60f_{note}}{B}
\]
where (B) is the measured blade count. This is a candidate mapping, not proof that the BPF tone is prominent or that the required RPM is safe. Per-fan acoustic spectra, minimum/maximum RPM, pitch accuracy, attack/release and shroud effects must be characterized.

MIDI note-on/note-off events can be scheduled as fan pitch requests; one independently controlled fan provides one fundamental voice, so the direct-wired four-port V1 has at most four concurrent fundamentals. A fan's natural harmonics are part of its timbre, not additional independently controlled voices. Pitch range may require octave folding or transposition.

Basic WAV support means decoding supported PCM WAV input into a reduced pitch/rhythm/envelope representation and rendering that representation as fan-score events. It does **not** mean reproducing the WAV samples or the original voice timbre. Fan inertia limits rapid transients and vibrato; sound level is coupled to operating point; a spinning cooling fan cannot provide true silence.

The audio scheduler must publish bounded target snapshots to an explicit safety arbiter. Core 1 remains the sole owner of LEDC and RPM controller state. Thermal/cooling demand, validated RPM limits, tach/stall handling, watchdogs and hardware faults always take priority. Note-off returns to the safe cooling target, never automatically to zero RPM. If the cooling target conflicts with the note's calibrated range, the voice is remapped or suspended. Audio must not fight the local RPM controller, phase correction or RPM-dither profile.

The requested first reference recording and its approximate dominant pitch contour are documented in [the fan audio synthesis handoff](FAN_AUDIO_SYNTHESIS_HANDOFF.md). No acoustic playback has yet been physically demonstrated.

The original design's other acoustic objectives remain separate:
1. PWM switching carrier above the audible band.
2. Beat-frequency reduction by locking fan RPM targets.
3. Blade-pass tonal reduction through mechanical rotor-phase offsets.
4. Deliberate fan-acoustic note synthesis.

RPM dithering, aerodynamic MIDI and motor-coil PWM audio are distinct profiles. Motor-coil audio is not a conventional four-wire fan capability; it would require separate motor-drive hardware and safety review.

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
4. bounded remote RPM and phase requests (I2SPI only if that optional transport is enabled); then
5. bounded fan-acoustic/MIDI requests.

A software fallback duty is not an independent hardware safety cutoff. Audio requests may not force a fan below a validated cooling minimum or outside its electrical/thermal limits.

## 9. Other transports

ESP-NOW is an optional wireless management/coordination path for arrays where a wired harness is not practical. I2SPI is an optional wired selection/data path only for remote SPI-controller modules. Whichever transport is used, one configured authority owns each remote hub's command lease; competing command writers are not allowed.

PoE/Ethernet remains a possible later fixed-installation option that needs external Ethernet and a standards-compliant PoE PD/power front end. It does not replace the local fan-power design.
