# Fan acoustic capture and tach-response tools

_Status: host-side analysis utility implemented; no physical fan capture has been recorded by this repository._

## Purpose

`tools/fan_audio_capture.py` analyzes two kinds of evidence needed by the fan-audio work:

1. A microphone WAV plus a synchronized RPM log, to measure blade-pass-frequency (BPF) peak location and local spectral prominence.
2. A target/measured-RPM CSV, to estimate rise time, settling time, final error and overshoot after RPM setpoint changes.

The tool is read-only with respect to source captures. It writes optional JSON reports, never sends commands to a fan, and has no ESP-IDF dependency. It currently analyzes BPF/harmonics and RPM step response; it does not analyze an electrical PWM-duty modulation sweep or validate an audio-frequency PWM input.

## A. Microphone spectrum

The `spectrum` subcommand accepts uncompressed integer PCM WAV (mono or stereo; 8/16/24/32-bit). Stereo is downmixed by channel average. Each Hann-windowed FFT frame reports the strongest spectral bin near the expected BPF and up to seven harmonics.

BPF is calculated from actual RPM when an RPM log is supplied:

`f_BPF = blade_count × RPM / 60`

The RPM log format is:

~~~csv
timestamp_s,rpm
0.000,1680
0.250,1682
0.500,1684
~~~

Timestamps are seconds from the exact same capture time-zero as the WAV. RPM values must be positive, timestamps strictly increase, and the analyzer refuses to extrapolate outside the log. Use tach-derived actual RPM, not only the commanded setpoint, whenever possible.

Example:

~~~bash
python3 tools/fan_audio_capture.py spectrum \
  --wav captures/fan-steady.wav \
  --blade-count 7 \
  --rpm-log captures/fan-rpm.csv \
  --fft-size 16384 \
  --hop-ms 250 \
  --search-band-hz 12 \
  --harmonics 4 \
  --output results/fan-spectrum.json
~~~

For a fixed-speed check without a tach log, `--rpm 1680` may be supplied. The report labels that value as caller-supplied, not tach-measured.

### Interpretation

- `peak_frequency_hz` is the strongest FFT bin inside the configured search band around the expected fundamental or harmonic.
- `frequency_error_hz` is peak-bin frequency minus expected frequency.
- `prominence_db` is peak level minus the median nearby FFT-bin level. It is a local diagnostic, not a standardized tonality metric.
- `peak_level_dbfs` and `local_floor_dbfs` are normalized PCM levels. They are **not dB SPL**; microphone calibration, sensitivity, preamp gain and acoustic geometry are not inferred.
- A strong BPF bin does not establish safe RPM, stable operation, musical quality or adequate separation from motor/commutation noise.

Choose FFT size to balance frequency resolution against time resolution. The default 16,384-sample frame is about 372 ms at 44.1 kHz. A smaller frame tracks faster RPM changes but gives coarser frequency bins. The JSON report records the exact configuration.

## B. Tachometer step response

The `steps` subcommand expects:

~~~csv
timestamp_s,target_rpm,measured_rpm
0.000,1000,1000
0.050,1000,1000
0.100,2000,1020
0.150,2000,1150
0.200,2000,1450
~~~

The target transition timestamp is the event time. The measured RPM should be derived from the fan tach signal using the characterized tach pulses-per-revolution and the same monotonic time base. The logger should sample fast enough to resolve the fan's response; retain the original raw log and document tach filtering and update cadence.

Example:

~~~bash
python3 tools/fan_audio_capture.py steps \
  --csv captures/fan-rpm-steps.csv \
  --settling-tolerance-percent 5 \
  --output results/fan-step-response.json
~~~

For every target transition, the report includes:
- interpolated 10–90% rise time where both crossings were observed;
- time to settle, where all remaining samples in that step segment stay within the configured fraction of step magnitude;
- overshoot as a percentage of step magnitude;
- median RPM over the last 20% of the segment and final median error;
- whether the observation segment ended at another target change.

A segment that ends before the response settles is reported as unsettled, not assigned a fabricated settling time. The settling calculation is based only on observed samples; it does not prove future stability.

## C. Capture procedure and provenance

For each fan, create a unique capture ID and record exact manufacturer/model/revision, blade count, tach PPR, documented PWM carrier range, actual measured carrier frequency, commanded duty, supply voltage, fan orientation, shroud/grille configuration, ambient conditions, microphone model/calibration, microphone position/distance/angle, preamp gain, sample rate/bit depth, and any audio processing. For a separate fixed-carrier duty-modulation investigation, also record modulation frequency, waveform and depth. Preserve raw WAV and CSV bytes and record their SHA-256 hashes with the report.

Recommended acquisition sequence:

1. Verify the fan's datasheet limits and the independent electrical/thermal safety setup before energizing it. Do not use this tool to discover a safe RPM range.
2. Run a single fan at a known, permitted setpoint and wait for a measured steady RPM. Capture the microphone WAV and tach RPM log with synchronized time-zero.
3. Repeat at several setpoints only within the approved operating range; include ascending and descending sweeps where safe.
4. Record a target-RPM step sequence with the target and actual tach-derived RPM at every sample. Retain enough samples after each step to establish settling.
5. Repeat the captures and document changed geometry or microphone placement as separate configurations.

Disable automatic gain control, noise suppression, echo cancellation and lossy compression for spectral captures. Avoid clipping. Fix microphone position and gain between comparisons. Acoustic calibration is required before interpreting absolute SPL. Do not combine unsynchronized microphone and tach files.

## Evidence boundary

The utility provides signal-analysis and response summaries, not a fan plant model. It does not infer blade count, safe RPM, minimum stable RPM, tach PPR, startup current, thermal limits, PWM response linearity, acoustic transfer functions or voice suitability. Synthetic tests verify the parser and calculations only. No physical fan capture or playback is claimed.

## Implementation and tests

- Analyzer: `tools/fan_audio_capture.py` (Python standard library only).
- Tests: `tests/test_fan_audio_capture.py`.
- CI: `host-audio-analysis` runs the tests on Python 3.10, 3.12 and 3.14.
