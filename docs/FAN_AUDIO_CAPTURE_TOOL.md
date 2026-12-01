# Fan acoustic capture and tach-response tools

_Status: host-side analysis utility implemented; no physical fan capture has been recorded by this repository._

## Purpose

`tools/fan_audio_capture.py` analyzes two kinds of evidence needed by the fan-audio work:

1. A microphone WAV plus a synchronized RPM log, to measure blade-pass-frequency (BPF) peak location and local spectral prominence.
2. A target/measured-RPM CSV, to estimate rise time, settling time, final error and overshoot after RPM setpoint changes.
3. A microphone WAV plus a synchronized, piecewise-constant PWM-duty-modulation log, to check for a spectral peak near the commanded modulation frequency while enforcing a declared carrier-frequency range.

The tool is read-only with respect to source captures. It writes optional JSON reports, never sends commands to a fan, and has no ESP-IDF dependency. It analyzes BPF/harmonics, RPM step response, and microphone peaks at logged duty-modulation frequencies while checking a configured in-range carrier. It does not control hardware or validate a fan.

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

## B. Fixed-carrier duty-modulation spectrum

The `modulation` subcommand analyzes a microphone recording against a synchronized log of the **duty-modulation frequency**. It does not vary the 4-wire PWM carrier and does not drive hardware.

The default carrier acceptance interval is 21–28 kHz, matching the standard four-wire fan interface. Narrow it to the exact fan manufacturer's documented range using `--carrier-min-hz` and `--carrier-max-hz`. Logs outside the configured range are rejected; the tool is not intended to analyze out-of-spec carrier experiments.

The CSV is a piecewise-constant step log: each row's values take effect at `timestamp_s` and remain active until the next row.

~~~csv
timestamp_s,stimulus_hz,carrier_hz,duty_percent,duty_depth_percent,waveform
0.000,440,25000,50,1,sine
2.000,440,25000,50,1,sine
4.000,660,25000,50,1,sine
6.000,660,25000,50,1,sine
~~~

Here `stimulus_hz` is the commanded rate of duty modulation, not the carrier. `duty_percent` is the mean duty setting, and `duty_depth_percent` is the peak deviation from that mean; the tool verifies that the resulting duty range stays between 0 and 100%. `carrier_hz` should be the carrier measured at the fan PWM pin, not merely the timer's configured value. The `waveform` field records the applied envelope shape (for example `sine`, `triangle`, or `square`).

Example:

~~~bash
python3 tools/fan_audio_capture.py modulation \
  --wav captures/fan-duty-modulation.wav \
  --log captures/fan-duty-modulation.csv \
  --fft-size 16384 \
  --hop-ms 100 \
  --search-band-hz 10 \
  --carrier-min-hz 21000 \
  --carrier-max-hz 28000 \
  --output results/fan-duty-modulation.json
~~~

The report measures the strongest microphone FFT bin around the logged stimulus frequency. It records measured windows and excludes windows whose FFT frames overlap a change in stimulus frequency, carrier, duty setting, depth or waveform. The step log must cover the entire WAV analysis interval; extrapolation is disabled.

This provides a repeatable way to inspect a physical recording. It does **not** prove that the fan produces the tone because of the PWM stimulus, that the fan manufacturer permits rapid duty modulation, or that the fan remains safe and thermally adequate. Keep the carrier in the exact fan's documented range, use a non-critical bench fan, and retain independent current, tach and temperature monitoring. The analyzer does not infer calibrated SPL.

## C. Tachometer step response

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

## D. Capture procedure and provenance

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
