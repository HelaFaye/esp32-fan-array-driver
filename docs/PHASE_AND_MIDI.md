# Phase-staggered fan control and MIDI playback

_Status: software requirements and timing primitives; acoustic performance is not yet validated._

## 1. PWM phase staggering

Each hub controls three or four fan channels. Each channel has a phase fraction in Q0.16:

- 0x0000 = 0 degrees
- 0x4000 = 90 degrees
- 0x8000 = 180 degrees
- 0xC000 = 270 degrees

For N evenly staggered channels, channel i receives phase floor(i × 65536 / N). A configurable base phase is then added modulo 65536. This gives a deterministic timing plan for 3- and 4-fan groups.

The timing core translates phase and duty into timer ticks. The optional MCPWM backend stages each channel's phase reload and comparator duty value, then applies all channels on one shared GPIO sync edge. Timer phase is loaded as period-minus-requested-phase so the next counter-zero/rising edge occurs at the requested phase. This register/API behavior still needs the QEMU waveform model and hardware capture to be independently verified.

Staggering the PWM **control signal** is distinct from synchronizing fan rotor or motor commutation phase. A shifted logic-level PWM input does not, by itself, prove that motor supply-current pulses are staggered. Any claimed vibration, acoustic, EMI, or power benefit must be measured on the selected fans and output circuit.

## 2. MIDI/acoustic model

The MIDI engine is a timestamped event scheduler. Events are placed on a hub-local monotonic timeline. Note-on, note-off, velocity, fan assignment, and playback time are kept separate from the electrical PWM command.

For reference, equal-tempered MIDI note frequency is:

f(note) = 440 × 2^((note − 69) / 12) Hz

A possible first acoustic model uses blade-pass frequency:

f_BPF = blade_count × RPM / 60

If the blade-pass fundamental is the desired tone, the estimated RPM is:

RPM = 60 × f(note) / blade_count

This is only an initial physical hypothesis. Fans may produce stronger tones at motor commutation, bearing, switching, or harmonic frequencies. Every fan model therefore needs an acoustic calibration profile containing measured dominant-frequency versus RPM and commanded-duty data. Note-to-duty mapping must come from that profile and stay inside the validated cooling envelope.

MIDI velocity is not inherently fan duty. Its mapping to target sound pressure or target RPM must be calibrated per fan model and constrained by thermal safety.

## 3. Mechanical response and limits

A fan rotor has inertia. It cannot be assumed to track arbitrary MIDI note transitions at audio rate. Playback quality depends on fan size, rotor inertia, blade count, motor control loop, available RPM range, and acoustic transfer function. Initial work should characterize attack/release time, stable pitch range, pitch error, sound-pressure level, and inter-fan interaction before claiming a playable instrument.

Polyphony can be assigned across the three or four fans in a hub. The sequencer must support overlapping notes and deterministic note-off handling, but should reject unplayable notes or use an explicitly documented fallback rather than silently overdriving a fan.

## 4. Cooling override

The thermal/fault controller always has priority. On over-temperature, stall, tach invalidity, loss of a required sensor, or a hardware fault, the hub cancels/suspends the affected audio request and applies the locally validated cooling policy. The MIDI scheduler cannot bypass fan minimum RPM, maximum RPM, startup, or fault limits.

## 5. Test progression

1. Verify Q0.16 phase math and deterministic event ordering with host-native tests.
2. Verify four-channel MCPWM timer synchronization on a real ESP32-S3 with a logic analyzer.
3. Extend qemu_esp32 with MCPWM waveform output and check phase/duty in VCD captures.
4. Measure each fan's RPM and acoustic spectrum across its operating range.
5. Build a MIDI note-to-acoustic calibration profile and measure note accuracy and latency.
6. Test simultaneous polyphony, note release, missed events, hub reset, and thermal override.
