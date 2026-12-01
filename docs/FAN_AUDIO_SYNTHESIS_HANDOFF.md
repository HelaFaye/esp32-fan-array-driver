# Fan-acoustic audio synthesis handoff

_Last updated: 2026-12-01 (America/Los_Angeles)_

## Goal and scope

The requested audio output is produced **by the cooling fans themselves**. Do not add a speaker, audio DAC, I2S codec or amplifier as the primary playback path. The first implementation target is a four-voice fan-acoustic synthesizer using the four independent fan channels on the ESP32-S3 SuperMini V1 hub.

This is a new acoustic operating mode layered over the existing local RPM controller. It is not a replacement for the fan controller and must never outrank cooling, tach/stall detection, temperature limits, electrical limits or hardware fault handling.

Two file types are in scope:

- **MIDI:** parse note-on/note-off and timing events, allocate concurrent notes to fan voices and map each note through a per-fan characterized acoustic profile (currently the BPF/RPM path; any electrical modulation path requires separate validation).
- **Basic WAV:** analyze or transform PCM WAV audio into a reduced pitch/rhythm/envelope event sequence (a fan score). WAV samples cannot be reproduced faithfully through ordinary four-wire fan inputs. This mode is acoustic sonification, not sample-accurate audio playback.

## Reference recording analyzed

The user supplied `(gizmo-sings).wav` as the first reference recording.

| Property | Result |
|---|---:|
| Container / encoding | RIFF/WAVE, signed PCM, 16-bit |
| Channels | 2 (highly correlated; correlation 0.9974) |
| Sample rate | 44,100 Hz |
| Duration | 28.9839 s |
| Peak absolute sample | 0.5602 |
| Overall RMS | -16.12 dBFS |
| SHA-256 | `50a00fee9923ae4b9c49963f33e4eed7b0fa861e30e10d5ce2508284156288c2` |

The binary recording is user-provided copyrighted media. **Do not add the WAV itself to this public repository.** The hash identifies the local input used for this analysis.

### First-pass pitch analysis

A mono downmix was resampled to 22.05 kHz and processed with librosa pYIN using a 2048-sample frame, 220-sample hop, C3–C7 search range and a voiced-probability threshold of 0.65. Stable regions generally had median voiced probability around 0.95–0.98.

This is a first-pass **dominant monophonic melody estimate**, not a verified transcription or a complete multi-pitch score. Low-confidence/unvoiced regions were discarded. Note boundaries are approximate because the analysis window spans about 93 ms and vibrato/transition regions can split or shift events. The short G♯4-to-G4 transition near 24 s should be reviewed as a possible glide rather than assumed to be two discrete notes.

| Approx. start (s) | Approx. end (s) | Dominant pitch |
|---:|---:|---|
| 1.42 | 2.31 | G4 |
| 3.31 | 4.10 | G4 |
| 5.00 | 8.25 | E5 |
| 8.71 | 9.29 | E5 |
| 10.31 | 13.43 | G5 |
| 13.66 | 14.29 | G5 |
| 14.98 | 18.17 | F5 |
| 19.17 | 19.57 | F5 |
| 20.91 | 21.90 | G5 |
| 22.04 | 23.41 | E5 |
| 23.95 | 24.10 | G♯4 (transition; verify) |
| 24.11 | 25.04 | G4 |
| 25.21 | 26.12 | E5 |
| 26.21 | 27.27 | G5 |
| 27.33 | 27.54 | F5 |
| 28.01 | 28.33 | E5 |

This is sufficient to create a first pitch-contour demonstration, but not enough to claim faithful reconstruction of the recording. The extractor tracked one dominant pitch; it did not establish that the complete clip contains no accompaniment or simultaneous pitches.

## Acoustic mechanism and mapping

Keep blade-pass frequency (BPF) as the currently modeled fan-native pitch path. Also distinguish it from electrical-drive acoustics; see [the PWM/audio interface review](FAN_PWM_AUDIO_RESEARCH.md). The four-wire PWM carrier is a speed-command interface, not a documented audio waveform input. For BPF:

\[
f_{BPF}=\frac{B\times RPM}{60}
\qquad
RPM_{target}=\frac{60\times f_{note}}{B}
\]

where (B) is the measured blade count for that specific fan. Actual acoustic spectra may have stronger motor/commutation tones or BPF harmonics, and BPF prominence varies with fan, shroud, grille and operating point. The formula is a starting model, not proof that the calculated pitch will be audible or musically dominant. Electrical PWM-related tones are a separate hypothesis and must not be inferred from the BPF equation.

The analyzed melody spans approximately G4 (392 Hz), G♯4 (415 Hz), E5 (659 Hz), F5 (698 Hz) and G5 (784 Hz). An initial one-octave-down mapping is worth testing:

| Original pitch | One octave down | BPF target (Hz) | RPM at 7 blades | RPM at 9 blades |
|---|---|---:|---:|---:|
| G4 | G3 | 196.00 | 1,680 | 1,307 |
| G♯4 | G♯3 | 207.65 | 1,780 | 1,384 |
| E5 | E4 | 329.63 | 2,825 | 2,198 |
| F5 | F4 | 349.23 | 2,993 | 2,328 |
| G5 | G4 | 392.00 | 3,360 | 2,613 |

The 7- and 9-blade columns are examples only. No blade count or RPM capability is established for the selected physical fans. Confirm each fan's blade count, safe RPM range, stable minimum, tach pulses/revolution, and acoustic spectrum before enabling this mapping. Per-fan octave folding or transposition may be needed to fit the real envelope.

## Simulator integration: steady-state blade-pass pitch screen

A companion steady-state BPF/pitch feasibility screen now exists in the MI50 cooling simulator on branch [`wip/fan-acoustic-kinematics`](https://github.com/HelaFaye/mi50-duct_shroud-sim-/tree/wip/fan-acoustic-kinematics), as draft PR [#1](https://github.com/HelaFaye/mi50-duct_shroud-sim-/pull/1). Its documentation is [`docs/FAN_ACOUSTIC_SIMULATION.md`](https://github.com/HelaFaye/mi50-duct_shroud-sim-/blob/wip/fan-acoustic-kinematics/docs/FAN_ACOUSTIC_SIMULATION.md).

The simulator already solves measured fan/system operating points and interpolates the source report's point-level RPM at each mathematical intersection. The new browser screen takes that RPM plus an explicitly user-entered blade count and calculates:

`f_BPF = B × RPM / 60`

It also reports the nearest equal-tempered note and cents deviation. The screen keeps BPF separate from the existing broadband SPL budget and does not infer tone amplitude, spectrum, motor/commutation masking, shroud transfer function, resonance, timbre, or transient response.

Use this as the **steady-state kinematic feasibility layer**, not as an acoustic plant model or a firmware control oracle. The measured Noctua Cybenetics datasets are laboratory fan data; the system resistance may still be a hypothetical screening input unless a compatible measured system curve is supplied. The current simulator applies one shared PWM setting to identical parallel fans, so it does not represent four separately scheduled musical voices.

The blade-count field is intentionally blank by default. It must be populated from the exact candidate fan. The browser-code commit `b20efcf41e2f7c485cf33e61818b75c2ba14e70d` passed the three-version/browser CI matrix. Later progress-documentation heads `433fdad74dbcaf7576a32fa8fa1231903c194a0b` and `739f7f0ecf57cb2b0850fa71dcd1004d6bdf836d` also passed all three matrix jobs; see [run 46600710473](https://github.com/HelaFaye/mi50-duct_shroud-sim-/actions/runs/46600710473) and [run 46600834659](https://github.com/HelaFaye/mi50-duct_shroud-sim-/actions/runs/46600834659). The PR remains draft and unmerged.

Firmware A1/A2 still require actual fan characterization and a physical note proof. In particular, this simulator screen does not replace measuring BPF prominence or RPM attack/release on the physical fan.

## Non-negotiable control and safety rules

1. **Cooling wins.** The final fan target must be arbitrated after the audio request: hardware/fault limits, thermal cooling demand and validated minimum RPM override the music target.
2. **No audio note may stop a fan.** MIDI note-off or WAV silence returns that fan to its safe local cooling setpoint, never to zero duty/RPM unless an independently validated cooling policy explicitly allows it.
3. If required cooling RPM is outside the note's calibrated pitch range, the voice is unavailable or the note is remapped. Never violate the cooling target to preserve a melody.
4. Preserve tach-loss, stall recovery, watchdog, power and temperature fault paths. Audio is a low-priority request source.
5. Keep the standard four-wire PWM carrier at the documented value (V1: 25 kHz). Do not lower Pin 4 carrier frequency into the audible range or PWM the 12 V supply unless the exact fan manufacturer explicitly documents that method. A fixed-carrier, audio-rate duty-modulation experiment is a separate unvalidated hypothesis; it is not implemented and must not bypass the RPM/safety controller. See [FAN_PWM_AUDIO_RESEARCH.md](FAN_PWM_AUDIO_RESEARCH.md).
6. Disable or explicitly arbitrate competing RPM-dither and rotor-phase acoustic modes while audio owns a voice. Do not let two controllers fight over one fan's RPM target.
7. Fan inertia imposes attack/release and pitch-slew limits. Measure them. Do not assume arbitrary MIDI note rates or fast vibrato are achievable.
8. Loudness/velocity is not independently controllable from pitch on a conventional four-wire fan. Any amplitude envelope is only an approximate, calibrated speed/timbre adjustment and must remain inside the cooling envelope.
9. A spinning fan always produces sound. The hub cannot create true silence while maintaining cooling. The steady cooling floor will remain audible.

## Recommended software partition

- Keep the existing 1 kHz Core 1 controller as the only owner of LEDC, PCNT/tach and per-fan controller state.
- Put MIDI parsing, file/score input and event scheduling on Core 0 or on a host-side tool. Publish complete, bounded audio target snapshots through a mailbox; never write LEDC or mutate the Core 1 controller directly from an audio parser.
- Insert one explicit target arbiter before the current RPM controller. Inputs include local thermal/cooling target, manual/host target, and optional audio target. The arbiter applies safety clamps and priority before the existing RPM loop.
- Represent an audio voice as a bounded event stream (voice, note/pitch, start, duration/note-off, velocity/optional envelope). The score format must be versioned and reject malformed timing, out-of-range voice IDs, overflow and unbounded queues.
- Start with a host-side WAV analyzer that converts source PCM into a compact fan-score event stream. This avoids requiring full multi-pitch analysis on the S3. MIDI can be parsed on-host initially as well; later add bounded Standard MIDI File Type 0/1 parsing on the hub if standalone playback is needed.
- The current repository does not yet implement audio file storage, USB mass-storage host, or a file-transfer command protocol. Do not imply that files can already be copied to the hub. Choose and document a transport before implementing standalone file playback; a host-streamed score is the smallest first prototype.
- Do not add I2S or an audio DAC for this fan-only requirement.

## Implementation sequence / exit criteria

### A0 — Reference analysis (partially complete)

- Input WAV metadata and SHA-256 recorded above.
- First-pass dominant pitch contour extracted.
- Remaining: human/spectrogram review of note boundaries, identify any simultaneous components, and preserve a reproducible host-side analysis script plus machine-readable score. No fan has yet reproduced a note.

### Host-side capture analysis available

The host-side measurement utility is `tools/fan_audio_capture.py`; its usage and CSV schemas are documented in [FAN_AUDIO_CAPTURE_TOOL.md](FAN_AUDIO_CAPTURE_TOOL.md).

- Use `spectrum` with the microphone WAV, the exact fan blade count and a synchronized `timestamp_s,rpm` tach log. It reports BPF/harmonic peak bins, frequency error and local prominence in dBFS.
- Use `steps` with `timestamp_s,target_rpm,measured_rpm` to estimate 10–90% rise time, settling time and overshoot.
- Use `modulation` with a synchronized piecewise-constant stimulus log to measure microphone peaks near the duty-modulation frequency; the tool checks the logged PWM carrier against the configured range (21–28 kHz by default) and excludes FFT windows crossing a setting change. It does not generate PWM or control a fan.
- The WAV and logs are inputs only; the utility never controls a fan or modifies the captures.
- dBFS/local FFT prominence is not calibrated SPL. Record microphone calibration and geometry separately.
- Synthetic tests validate software behavior only. No actual fan data has been generated and no safe RPM envelope is inferred.

### A1 — Characterize one real fan

For every candidate fan model, record exact part number, blade count, tach PPR, PWM electrical requirements and validated RPM range. Keep the PWM carrier within the exact fan's documented range. Sweep RPM only inside the safe range and capture:
- tach-derived actual RPM and settling time for up/down setpoint steps;
- acoustic spectrum with microphone position and calibration recorded;
- BPF peak and harmonics versus RPM;
- dominant motor/commutation tones and competing peaks;
- loudness/tonal variation, resonance and usable note range;
- behavior with the intended shroud/grille and with neighboring fans running.

If the fixed-carrier duty-modulation hypothesis is later tested, use a non-critical bench fan, retain the 25 kHz carrier, and log measured carrier, duty baseline/depth, modulation frequency, RPM, supply current and synchronized microphone audio. Do not use this experiment to establish a safe operating limit.

Exit only when a measured mapping from requested note to safe RPM and observed acoustic peak exists for that fan.

### A2 — Single-fan pitch proof

- Add a host tool to map MIDI note numbers/frequencies to a characterized fan profile.
- Add a bounded audio target request path through the safety arbiter.
- Play slow single-note steps and a short melody on one physical fan.
- Measure pitch error, onset/settling, note release behavior and cooling override.
- Keep output enable disabled by default until a specific fan profile and limits are provided.

### A3 — MIDI and four-voice scheduler

- Support Standard MIDI File note-on/note-off and tempo conversion; initially prioritize Type 0/1 and explicitly document unsupported meta-events/controllers.
- One note per physical fan voice; four simultaneously sounding fundamentals maximum on the direct-wired four-port hub. Natural fan harmonics are not additional independent voices.
- Add voice allocation/stealing policy, transposition/octave folding, rests, note release to cooling floor and bounded event queues.
- Test timing determinism and all safety overrides in strict native tests.

### A4 — Basic WAV sonification

- Define supported input precisely: start with uncompressed PCM WAV (16-bit integer; mono/stereo) and reject unsupported codec/bit-depth/channel layouts cleanly.
- Host-side analysis should estimate dominant pitches, onset/offset, rhythm and a coarse envelope; optionally extract up to four simultaneous components only after multi-pitch quality is demonstrated.
- Convert that analysis into the same versioned fan-score format used by MIDI.
- This renders an approximation of pitch/rhythm through fan acoustics; it does not reproduce WAV samples or the source timbre.

### A5 — Physical validation and refinement

- Compare acoustic recordings of fan output against the reference pitch contour and timing.
- Quantify pitch error, note-on latency, settling time, note-off behavior, voice cross-talk and available polyphony.
- Test simultaneous cooling load and inject tach loss, stall, thermal alarm, power loss and host disconnect; all must override audio safely.
- Only then consider timbre/envelope improvements or more fan voices.

## Required tests

Native tests: MIDI delta-time/tempo conversion, malformed file rejection, note-on/off, voice allocation, overlapping notes, queue bounds, BPF pitch-to-RPM mapping, octave folding, per-fan calibration, min/max RPM clamp, note-off-to-cooling-floor, thermal override, tach fault override, stale-score expiry and scheduler wrap/overflow.

Emulator tests: event scheduling and command/arbiter logic can be tested with a fake fan plant and fault injection. QEMU cannot establish acoustic tone, microphone SPL, fan inertia, motor resonance or actual blade-pass prominence.

Physical tests: oscilloscope/logic analyzer for 25 kHz fan PWM and tach electrical levels; independent RPM measurement; current/inrush logging; microphone/spectrum capture; repeatable fan/shroud geometry and room/mic placement.

## Current status and next engineer instructions

**Status:** requirements and one reference clip analyzed; no firmware, audio parser, score format, acoustic model or physical playback implementation exists yet. The existing RPM controller is reusable, but audio requests must go through a new arbiter and may not write hardware directly.

Next engineer should begin at A1, not start by writing a WAV player or changing the PWM carrier. The PWM interface review establishes that standard four-wire fans require their documented carrier range; no current candidate is approved for audio-frequency carrier input. First identify the exact fan model(s), confirm the interface, blade count, tach PPR and independently validated RPM range; then collect a 25 kHz baseline capture and use the host utility to measure BPF prominence and RPM step response. Only after baseline characterization should a fixed-carrier duty-modulation experiment be considered. Use the supplied pitch contour as a test vector, verify the fan can produce even one stable note, then add the MIDI scheduler. Keep the original WAV outside the repository; use its SHA-256 above to identify the reference during local testing.

Relevant existing design:
- `docs/ARCHITECTURE.md` — real-time control partition, PWM/acoustic modes and safety priority.
- `docs/FAN_CONTROLLER_FIRMWARE.md` — current LEDC/PCNT/GPIO implementation and outputs-disabled status.
- `docs/DEVELOPMENT_PLAN.md` — milestone plan.
- `docs/PROGRESS.md` — verified software state and current evidence boundaries.
