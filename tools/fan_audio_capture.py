#!/usr/bin/env python3
"""Analyze fan microphone captures and tach logs without modifying source data.

The spectrum command measures BPF/harmonic peak prominence in normalized PCM
spectra (dBFS, not calibrated dB SPL). The steps command summarizes tach-RPM
response to target changes. Neither command controls a fan or validates safety.
"""

from __future__ import annotations

import argparse
import bisect
import csv
import hashlib
import json
import math
import os
import statistics
import struct
import sys
import tempfile
import wave
from pathlib import Path
from typing import Any, Iterable

REPORT_VERSION = "1.1"
MIN_FFT_SIZE = 1024
MAX_FFT_SIZE = 65536
SUPPORTED_SAMPLE_WIDTHS = (1, 2, 3, 4)


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _positive_finite(value: float, label: str) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValueError(f"{label} must be finite and greater than zero")
    result = float(value)
    if not math.isfinite(result) or result <= 0.0:
        raise ValueError(f"{label} must be finite and greater than zero")
    return result


def _finite_csv_number(value: str | None, label: str, row: int) -> float:
    try:
        result = float(value)  # type: ignore[arg-type]
    except (TypeError, ValueError) as exc:
        raise ValueError(f"CSV row {row}: {label} must be numeric") from exc
    if not math.isfinite(result):
        raise ValueError(f"CSV row {row}: {label} must be finite")
    return result


def _decode_pcm(raw: bytes, sample_width: int, channels: int) -> list[float]:
    """Decode PCM frames to a mono floating-point downmix in [-1, 1]."""
    if sample_width not in SUPPORTED_SAMPLE_WIDTHS:
        raise ValueError(
            f"unsupported PCM sample width {sample_width} bytes; supported widths are 1, 2, 3 and 4"
        )
    frame_bytes = sample_width * channels
    if len(raw) % frame_bytes:
        raise ValueError("WAV data size is not a whole number of interleaved PCM frames")

    samples: list[float] = []
    if sample_width == 1:
        scale = 128.0
        for offset in range(0, len(raw), frame_bytes):
            frame = [(raw[offset + c] - 128) / scale for c in range(channels)]
            samples.append(math.fsum(frame) / channels)
    elif sample_width == 2:
        unpacker = struct.Struct("<" + "h" * channels)
        scale = 32768.0
        for offset in range(0, len(raw), frame_bytes):
            frame = unpacker.unpack_from(raw, offset)
            samples.append(math.fsum(value / scale for value in frame) / channels)
    elif sample_width == 3:
        scale = 8388608.0
        for offset in range(0, len(raw), frame_bytes):
            frame_values = []
            for channel in range(channels):
                start = offset + channel * 3
                value = raw[start] | (raw[start + 1] << 8) | (raw[start + 2] << 16)
                if value & 0x800000:
                    value -= 1 << 24
                frame_values.append(value / scale)
            samples.append(math.fsum(frame_values) / channels)
    else:
        unpacker = struct.Struct("<" + "i" * channels)
        scale = 2147483648.0
        for offset in range(0, len(raw), frame_bytes):
            frame = unpacker.unpack_from(raw, offset)
            samples.append(math.fsum(value / scale for value in frame) / channels)
    return samples


def read_pcm_wav(path: str | Path) -> tuple[dict[str, Any], list[float]]:
    """Read mono/stereo integer PCM WAV; reject compressed or unsupported audio."""
    wav_path = Path(path)
    try:
        with wave.open(str(wav_path), "rb") as handle:
            channels = handle.getnchannels()
            sample_rate = handle.getframerate()
            sample_width = handle.getsampwidth()
            frame_count = handle.getnframes()
            compression = handle.getcomptype()
            compression_name = handle.getcompname()
            if compression != "NONE":
                raise ValueError(
                    f"unsupported WAV compression {compression!r} ({compression_name}); uncompressed PCM is required"
                )
            if channels not in (1, 2):
                raise ValueError(f"WAV must be mono or stereo; received {channels} channels")
            if sample_rate <= 0 or frame_count <= 0:
                raise ValueError("WAV must have a positive sample rate and at least one sample frame")
            raw = handle.readframes(frame_count)
    except wave.Error as exc:
        raise ValueError(f"could not read WAV: {exc}") from exc

    samples = _decode_pcm(raw, sample_width, channels)
    if len(samples) != frame_count:
        raise ValueError("WAV frame count does not match decoded PCM data")
    if not samples:
        raise ValueError("WAV contains no decoded samples")

    metadata = {
        "path": str(wav_path),
        "sha256": sha256_file(wav_path),
        "sample_rate_hz": sample_rate,
        "channels": channels,
        "sample_width_bytes": sample_width,
        "bits_per_sample": sample_width * 8,
        "frame_count": frame_count,
        "duration_s": frame_count / sample_rate,
        "compression": compression,
        "amplitude_basis": "normalized integer PCM full scale; dBFS only, not calibrated dB SPL",
    }
    return metadata, samples


def read_rpm_log(path: str | Path) -> list[tuple[float, float]]:
    """Read a timestamp_s,rpm log; timestamps must be strictly increasing."""
    csv_path = Path(path)
    records: list[tuple[float, float]] = []
    with csv_path.open("r", newline="", encoding="utf-8-sig") as handle:
        reader = csv.DictReader(handle)
        required = {"timestamp_s", "rpm"}
        missing = required - set(reader.fieldnames or ())
        if missing:
            raise ValueError(
                f"{csv_path}: missing required column(s): {', '.join(sorted(missing))}"
            )
        for row_number, row in enumerate(reader, start=2):
            timestamp = _finite_csv_number(row.get("timestamp_s"), "timestamp_s", row_number)
            rpm = _finite_csv_number(row.get("rpm"), "rpm", row_number)
            if timestamp < 0.0:
                raise ValueError(f"CSV row {row_number}: timestamp_s must be non-negative")
            if rpm <= 0.0:
                raise ValueError(f"CSV row {row_number}: rpm must be greater than zero")
            if records and timestamp <= records[-1][0]:
                raise ValueError(f"CSV row {row_number}: timestamp_s must be strictly increasing")
            records.append((timestamp, rpm))
    if len(records) < 2:
        raise ValueError("RPM log must contain at least two samples")
    return records


def interpolate_rpm(samples: list[tuple[float, float]], timestamp_s: float) -> float:
    """Linear interpolation within the recorded time range; never extrapolate."""
    if not samples:
        raise ValueError("RPM log is empty")
    if timestamp_s < samples[0][0] or timestamp_s > samples[-1][0]:
        raise ValueError(
            f"audio window at {timestamp_s:.6g} s is outside RPM log range "
            f"({samples[0][0]:.6g}–{samples[-1][0]:.6g} s); extrapolation is disabled"
        )
    times = [item[0] for item in samples]
    right = bisect.bisect_right(times, timestamp_s)
    if right == 0:
        return samples[0][1]
    if right >= len(samples):
        return samples[-1][1]
    t0, r0 = samples[right - 1]
    t1, r1 = samples[right]
    fraction = (timestamp_s - t0) / (t1 - t0)
    return r0 + (r1 - r0) * fraction


def _fft(values: list[complex]) -> None:
    """In-place radix-2 Cooley-Tukey FFT."""
    size = len(values)
    j = 0
    for i in range(1, size):
        bit = size >> 1
        while j & bit:
            j ^= bit
            bit >>= 1
        j ^= bit
        if i < j:
            values[i], values[j] = values[j], values[i]

    length = 2
    while length <= size:
        angle = -2.0 * math.pi / length
        step = complex(math.cos(angle), math.sin(angle))
        half = length >> 1
        for start in range(0, size, length):
            rotation = 1.0 + 0.0j
            for offset in range(half):
                even = values[start + offset]
                odd = values[start + offset + half] * rotation
                values[start + offset] = even + odd
                values[start + offset + half] = even - odd
                rotation *= step
        length <<= 1


def spectrum_magnitudes(samples: list[float]) -> tuple[list[float], float]:
    """Return single-sided peak amplitudes normalized to full-scale PCM."""
    size = len(samples)
    if size < MIN_FFT_SIZE or size > MAX_FFT_SIZE or size & (size - 1):
        raise ValueError(
            f"FFT size must be a power of two from {MIN_FFT_SIZE} through {MAX_FFT_SIZE}"
        )
    windowed: list[complex] = []
    window_sum = 0.0
    denominator = size - 1
    for index, sample in enumerate(samples):
        window = 0.5 - 0.5 * math.cos(2.0 * math.pi * index / denominator)
        window_sum += window
        windowed.append(complex(sample * window, 0.0))
    _fft(windowed)
    scale = 2.0 / window_sum
    magnitudes = [abs(windowed[index]) * scale for index in range(size // 2 + 1)]
    magnitudes[0] *= 0.5
    magnitudes[-1] *= 0.5
    return magnitudes, window_sum


def _dbfs(amplitude: float) -> float:
    return 20.0 * math.log10(max(amplitude, 1e-15))


def _tone_measurement(
    magnitudes: list[float],
    sample_rate_hz: int,
    expected_hz: float,
    search_band_hz: float,
) -> dict[str, float]:
    """Find the strongest bin near a target and compare it with local spectral floor."""
    nyquist = sample_rate_hz / 2.0
    if expected_hz <= 0.0 or expected_hz >= nyquist:
        raise ValueError(
            f"expected tone {expected_hz:.6g} Hz must be between 0 and Nyquist ({nyquist:.6g} Hz)"
        )
    bin_hz = sample_rate_hz / (2 * (len(magnitudes) - 1))
    low = max(1, math.ceil((expected_hz - search_band_hz) / bin_hz))
    high = min(len(magnitudes) - 1, math.floor((expected_hz + search_band_hz) / bin_hz))
    if low > high:
        raise ValueError(f"search band around {expected_hz:.6g} Hz contains no FFT bins")
    peak_index = max(range(low, high + 1), key=lambda index: magnitudes[index])
    peak_amplitude = magnitudes[peak_index]
    peak_frequency = peak_index * bin_hz

    local_span_hz = max(4.0 * search_band_hz, 20.0)
    floor_low = max(1, math.ceil((peak_frequency - local_span_hz) / bin_hz))
    floor_high = min(len(magnitudes) - 1, math.floor((peak_frequency + local_span_hz) / bin_hz))
    guard_bins = max(2, math.ceil(search_band_hz / bin_hz))
    floor_values = [
        magnitudes[index]
        for index in range(floor_low, floor_high + 1)
        if abs(index - peak_index) > guard_bins
    ]
    noise_floor = statistics.median(floor_values) if floor_values else 0.0
    return {
        "expected_frequency_hz": expected_hz,
        "peak_frequency_hz": peak_frequency,
        "frequency_error_hz": peak_frequency - expected_hz,
        "peak_level_dbfs": _dbfs(peak_amplitude),
        "local_floor_dbfs": _dbfs(noise_floor),
        "prominence_db": _dbfs(peak_amplitude) - _dbfs(noise_floor),
    }


def analyze_spectrum(
    wav_path: str | Path,
    *,
    blade_count: int,
    rpm: float | None = None,
    rpm_log_path: str | Path | None = None,
    fft_size: int = 16384,
    hop_ms: float = 250.0,
    search_band_hz: float = 12.0,
    harmonic_count: int = 4,
) -> dict[str, Any]:
    """Analyze BPF and harmonics in successive WAV windows."""
    if isinstance(blade_count, bool) or not isinstance(blade_count, int) or blade_count < 1:
        raise ValueError("blade_count must be a positive integer")
    if (rpm is None) == (rpm_log_path is None):
        raise ValueError("provide exactly one of rpm or rpm_log_path")
    if rpm is not None:
        rpm = _positive_finite(rpm, "rpm")
    if rpm_log_path is not None:
        rpm_samples = read_rpm_log(rpm_log_path)
    else:
        rpm_samples = None
    if isinstance(fft_size, bool) or not isinstance(fft_size, int):
        raise ValueError("fft_size must be an integer")
    if fft_size < MIN_FFT_SIZE or fft_size > MAX_FFT_SIZE or fft_size & (fft_size - 1):
        raise ValueError(
            f"fft_size must be a power of two from {MIN_FFT_SIZE} through {MAX_FFT_SIZE}"
        )
    hop_ms = _positive_finite(hop_ms, "hop_ms")
    search_band_hz = _positive_finite(search_band_hz, "search_band_hz")
    if isinstance(harmonic_count, bool) or not isinstance(harmonic_count, int) or not 1 <= harmonic_count <= 8:
        raise ValueError("harmonic_count must be an integer from 1 through 8")

    wav_metadata, samples = read_pcm_wav(wav_path)
    sample_rate = int(wav_metadata["sample_rate_hz"])
    if sample_rate / 2.0 <= blade_count * (rpm or 1.0) / 60.0:
        raise ValueError("BPF target must be below the WAV Nyquist frequency")
    hop_samples = max(1, round(sample_rate * hop_ms / 1000.0))
    if len(samples) < fft_size:
        raise ValueError(
            f"WAV has {len(samples)} samples; at least {fft_size} are required for the selected FFT size"
        )

    windows: list[dict[str, Any]] = []
    for start in range(0, len(samples) - fft_size + 1, hop_samples):
        frame = samples[start : start + fft_size]
        magnitudes, _ = spectrum_magnitudes(frame)
        start_s = start / sample_rate
        center_s = (start + (fft_size - 1) / 2.0) / sample_rate
        current_rpm = (
            interpolate_rpm(rpm_samples, center_s) if rpm_samples is not None else rpm
        )
        assert current_rpm is not None
        expected_bpf = blade_count * current_rpm / 60.0
        harmonics: list[dict[str, Any]] = []
        for harmonic in range(1, harmonic_count + 1):
            expected = expected_bpf * harmonic
            if expected >= sample_rate / 2.0:
                harmonics.append({
                    "harmonic": harmonic,
                    "expected_frequency_hz": expected,
                    "status": "above_nyquist",
                })
            else:
                measurement = _tone_measurement(
                    magnitudes, sample_rate, expected, search_band_hz
                )
                harmonics.append({
                    "harmonic": harmonic,
                    "status": "measured",
                    **measurement,
                })
        fundamental = harmonics[0]
        windows.append({
            "start_s": start_s,
            "center_s": center_s,
            "rpm": current_rpm,
            "expected_bpf_hz": expected_bpf,
            "fundamental": fundamental,
            "harmonics": harmonics,
        })

    if rpm_samples is not None:
        rpm_basis = {
            "type": "timestamped_tach_log",
            "path": str(rpm_log_path),
            "sha256": sha256_file(Path(rpm_log_path)),
            "interpolation": "linear; extrapolation disabled",
        }
    else:
        rpm_basis = {
            "type": "caller_supplied_constant",
            "rpm": rpm,
            "tach_measured": False,
        }
    return {
        "report_version": REPORT_VERSION,
        "analysis": "fan_bpf_spectrum",
        "capture": wav_metadata,
        "fan": {"blade_count": blade_count, "rpm_basis": rpm_basis},
        "parameters": {
            "fft_size_samples": fft_size,
            "fft_bin_width_hz": sample_rate / fft_size,
            "hop_ms": hop_ms,
            "search_band_hz": search_band_hz,
            "harmonic_count": harmonic_count,
            "window": "Hann",
        },
        "windows": windows,
        "interpretation_limits": [
            "spectral levels are dBFS from normalized PCM, not calibrated dB SPL",
            "BPF peak prominence is relative to a local FFT-bin median, not a standardized tonality metric",
            "microphone response, gain, distance, room, shroud transfer function and acoustic calibration are not inferred",
            "a peak near BPF does not prove that the fan is safe, stable, or suitable as a musical voice",
            "the RPM log must share the WAV capture time base; no timestamp extrapolation is performed",
        ],
    }



def _read_modulation_log(path: str | Path) -> list[dict[str, Any]]:
    """Read piecewise-constant stimulus metadata synchronized to a microphone WAV."""
    csv_path = Path(path)
    records: list[dict[str, Any]] = []
    with csv_path.open("r", newline="", encoding="utf-8-sig") as handle:
        reader = csv.DictReader(handle)
        required = {
            "timestamp_s",
            "stimulus_hz",
            "carrier_hz",
            "duty_percent",
            "duty_depth_percent",
            "waveform",
        }
        missing = required - set(reader.fieldnames or ())
        if missing:
            raise ValueError(
                f"{csv_path}: missing required column(s): {', '.join(sorted(missing))}"
            )
        for row_number, row in enumerate(reader, start=2):
            timestamp = _finite_csv_number(row.get("timestamp_s"), "timestamp_s", row_number)
            stimulus = _finite_csv_number(row.get("stimulus_hz"), "stimulus_hz", row_number)
            carrier = _finite_csv_number(row.get("carrier_hz"), "carrier_hz", row_number)
            duty = _finite_csv_number(row.get("duty_percent"), "duty_percent", row_number)
            depth = _finite_csv_number(row.get("duty_depth_percent"), "duty_depth_percent", row_number)
            waveform = (row.get("waveform") or "").strip().lower()
            if timestamp < 0.0:
                raise ValueError(f"CSV row {row_number}: timestamp_s must be non-negative")
            if stimulus <= 0.0:
                raise ValueError(f"CSV row {row_number}: stimulus_hz must be greater than zero")
            if carrier <= 0.0:
                raise ValueError(f"CSV row {row_number}: carrier_hz must be greater than zero")
            if not 0.0 <= duty <= 100.0:
                raise ValueError(f"CSV row {row_number}: duty_percent must be between 0 and 100")
            if depth < 0.0 or duty - depth < 0.0 or duty + depth > 100.0:
                raise ValueError(
                    f"CSV row {row_number}: duty modulation depth must keep duty within 0–100 percent"
                )
            if not waveform:
                raise ValueError(f"CSV row {row_number}: waveform must be non-empty")
            if records and timestamp <= records[-1]["timestamp_s"]:
                raise ValueError(f"CSV row {row_number}: timestamp_s must be strictly increasing")
            records.append({
                "timestamp_s": timestamp,
                "stimulus_hz": stimulus,
                "carrier_hz": carrier,
                "duty_percent": duty,
                "duty_depth_percent": depth,
                "waveform": waveform,
            })
    if len(records) < 2:
        raise ValueError("modulation log must contain at least two samples")
    return records


def _modulation_state_index(
    records: list[dict[str, Any]],
    timestamps: list[float],
    timestamp_s: float,
) -> int:
    """Return the active step-state index; logs use zero-order hold, never extrapolate."""
    if timestamp_s < timestamps[0] or timestamp_s > timestamps[-1]:
        raise ValueError(
            f"audio window at {timestamp_s:.6g} s is outside modulation log range "
            f"({timestamps[0]:.6g}–{timestamps[-1]:.6g} s); extrapolation is disabled"
        )
    return bisect.bisect_right(timestamps, timestamp_s) - 1


def analyze_modulation_spectrum(
    wav_path: str | Path,
    log_path: str | Path,
    *,
    fft_size: int = 16384,
    hop_ms: float = 100.0,
    search_band_hz: float = 10.0,
    carrier_min_hz: float = 21000.0,
    carrier_max_hz: float = 28000.0,
) -> dict[str, Any]:
    """Measure microphone peaks at a logged duty-modulation stimulus frequency.

    Each CSV row defines a piecewise-constant test setting beginning at
    timestamp_s. FFT windows that cross any setting transition are marked
    and excluded from the tone measurement.
    """
    if isinstance(fft_size, bool) or not isinstance(fft_size, int):
        raise ValueError("fft_size must be an integer")
    if fft_size < MIN_FFT_SIZE or fft_size > MAX_FFT_SIZE or fft_size & (fft_size - 1):
        raise ValueError(
            f"fft_size must be a power of two from {MIN_FFT_SIZE} through {MAX_FFT_SIZE}"
        )
    hop_ms = _positive_finite(hop_ms, "hop_ms")
    search_band_hz = _positive_finite(search_band_hz, "search_band_hz")
    carrier_min_hz = _positive_finite(carrier_min_hz, "carrier_min_hz")
    carrier_max_hz = _positive_finite(carrier_max_hz, "carrier_max_hz")
    if carrier_min_hz >= carrier_max_hz:
        raise ValueError("carrier_min_hz must be less than carrier_max_hz")

    records = _read_modulation_log(log_path)
    for row_number, record in enumerate(records, start=2):
        carrier = record["carrier_hz"]
        if carrier < carrier_min_hz or carrier > carrier_max_hz:
            raise ValueError(
                f"modulation log row {row_number}: carrier_hz {carrier:.6g} is outside "
                f"the configured {carrier_min_hz:.6g}–{carrier_max_hz:.6g} Hz range; "
                "out-of-range carrier experiments are not analyzed"
            )

    wav_metadata, samples = read_pcm_wav(wav_path)
    sample_rate = int(wav_metadata["sample_rate_hz"])
    hop_samples = max(1, round(sample_rate * hop_ms / 1000.0))
    if len(samples) < fft_size:
        raise ValueError(
            f"WAV has {len(samples)} samples; at least {fft_size} are required for the selected FFT size"
        )

    timestamps = [record["timestamp_s"] for record in records]
    state_fields = (
        "stimulus_hz",
        "carrier_hz",
        "duty_percent",
        "duty_depth_percent",
        "waveform",
    )
    windows: list[dict[str, Any]] = []
    for start in range(0, len(samples) - fft_size + 1, hop_samples):
        start_s = start / sample_rate
        end_s = (start + fft_size - 1) / sample_rate
        center_s = (start + (fft_size - 1) / 2.0) / sample_rate
        start_index = _modulation_state_index(records, timestamps, start_s)
        end_index = _modulation_state_index(records, timestamps, end_s)
        center_index = _modulation_state_index(records, timestamps, center_s)
        state = records[center_index]
        crossed_transition = any(
            any(records[index][field] != state[field] for field in state_fields)
            for index in range(start_index, end_index + 1)
        )
        window = {
            "start_s": start_s,
            "center_s": center_s,
            "end_s": end_s,
            "expected_tone_hz": state["stimulus_hz"],
            "carrier_hz": state["carrier_hz"],
            "duty_percent": state["duty_percent"],
            "duty_depth_percent": state["duty_depth_percent"],
            "waveform": state["waveform"],
        }
        if crossed_transition:
            window["status"] = "transition_window_excluded"
            windows.append(window)
            continue

        expected_hz = float(state["stimulus_hz"])
        if expected_hz >= sample_rate / 2.0:
            raise ValueError(
                f"stimulus_hz {expected_hz:.6g} must be below WAV Nyquist "
                f"({sample_rate / 2.0:.6g} Hz)"
            )
        magnitudes, _ = spectrum_magnitudes(samples[start : start + fft_size])
        measurement = _tone_measurement(
            magnitudes, sample_rate, expected_hz, search_band_hz
        )
        window["status"] = "measured"
        window["measurement"] = measurement
        windows.append(window)

    source = Path(log_path)
    measured_count = sum(window["status"] == "measured" for window in windows)
    return {
        "report_version": REPORT_VERSION,
        "analysis": "fan_duty_modulation_tone_spectrum",
        "capture": wav_metadata,
        "stimulus_log": {
            "path": str(source),
            "sha256": sha256_file(source),
            "record_count": len(records),
            "timestamp_semantics": "piecewise-constant settings; each row applies from timestamp_s until the next row",
            "carrier_frequency_range_hz": {
                "minimum": carrier_min_hz,
                "maximum": carrier_max_hz,
            },
        },
        "parameters": {
            "fft_size_samples": fft_size,
            "fft_bin_width_hz": sample_rate / fft_size,
            "hop_ms": hop_ms,
            "search_band_hz": search_band_hz,
            "window": "Hann",
        },
        "window_counts": {
            "measured": measured_count,
            "transition_excluded": len(windows) - measured_count,
        },
        "windows": windows,
        "interpretation_limits": [
            "the stimulus frequency is the logged duty-modulation command, not the PWM carrier",
            "carrier frequency is checked against the configured range but is not independently measured by this tool",
            "spectral levels are dBFS from normalized PCM, not calibrated dB SPL",
            "a microphone peak near the stimulus frequency does not establish causality, stable fan operation, cooling adequacy, or suitability as a musical voice",
            "transition-crossing FFT windows are excluded; capture and stimulus log must share a synchronized time base",
            "this command analyzes captures only and never generates PWM or controls fan hardware",
        ],
    }

def _read_step_log(path: str | Path) -> list[dict[str, float]]:
    csv_path = Path(path)
    records: list[dict[str, float]] = []
    with csv_path.open("r", newline="", encoding="utf-8-sig") as handle:
        reader = csv.DictReader(handle)
        required = {"timestamp_s", "target_rpm", "measured_rpm"}
        missing = required - set(reader.fieldnames or ())
        if missing:
            raise ValueError(
                f"{csv_path}: missing required column(s): {', '.join(sorted(missing))}"
            )
        for row_number, row in enumerate(reader, start=2):
            timestamp = _finite_csv_number(row.get("timestamp_s"), "timestamp_s", row_number)
            target = _finite_csv_number(row.get("target_rpm"), "target_rpm", row_number)
            measured = _finite_csv_number(row.get("measured_rpm"), "measured_rpm", row_number)
            if timestamp < 0.0:
                raise ValueError(f"CSV row {row_number}: timestamp_s must be non-negative")
            if target <= 0.0:
                raise ValueError(f"CSV row {row_number}: target_rpm must be greater than zero")
            if measured < 0.0:
                raise ValueError(f"CSV row {row_number}: measured_rpm must be non-negative")
            if records and timestamp <= records[-1]["timestamp_s"]:
                raise ValueError(f"CSV row {row_number}: timestamp_s must be strictly increasing")
            records.append({
                "timestamp_s": timestamp,
                "target_rpm": target,
                "measured_rpm": measured,
            })
    if len(records) < 3:
        raise ValueError("step-response log must contain at least three samples")
    return records


def _crossing_time(
    segment: list[dict[str, float]],
    step_time: float,
    threshold: float,
    direction: float,
) -> float | None:
    for index, current in enumerate(segment):
        value = current["measured_rpm"]
        reached = value >= threshold if direction > 0 else value <= threshold
        if reached:
            if index == 0:
                return current["timestamp_s"] - step_time
            previous = segment[index - 1]
            previous_value = previous["measured_rpm"]
            denominator = value - previous_value
            if denominator == 0.0:
                return current["timestamp_s"] - step_time
            fraction = (threshold - previous_value) / denominator
            fraction = min(max(fraction, 0.0), 1.0)
            crossing = previous["timestamp_s"] + fraction * (
                current["timestamp_s"] - previous["timestamp_s"]
            )
            return crossing - step_time
    return None


def analyze_step_response(
    csv_path: str | Path,
    *,
    settling_tolerance_fraction: float = 0.05,
) -> dict[str, Any]:
    """Summarize every target-RPM transition in a timestamped tach log."""
    tolerance_fraction = _positive_finite(
        settling_tolerance_fraction, "settling_tolerance_fraction"
    )
    if tolerance_fraction >= 0.5:
        raise ValueError("settling_tolerance_fraction must be less than 0.5")
    records = _read_step_log(csv_path)
    transition_indices = [
        index
        for index in range(1, len(records))
        if records[index]["target_rpm"] != records[index - 1]["target_rpm"]
    ]
    if not transition_indices:
        raise ValueError("step-response log contains no target_rpm transitions")

    steps: list[dict[str, Any]] = []
    for step_number, start_index in enumerate(transition_indices, start=1):
        end_index = (
            transition_indices[step_number]
            if step_number < len(transition_indices)
            else len(records)
        )
        segment = records[start_index:end_index]
        previous_measured = records[start_index - 1]["measured_rpm"]
        target = records[start_index]["target_rpm"]
        step_time = records[start_index]["timestamp_s"]
        delta = target - previous_measured
        magnitude = abs(delta)
        direction = 1.0 if delta >= 0.0 else -1.0
        tolerance_rpm = magnitude * tolerance_fraction
        tail_count = max(1, math.ceil(len(segment) * 0.2))
        final_rpm = statistics.median(
            item["measured_rpm"] for item in segment[-tail_count:]
        )
        final_error = final_rpm - target
        overshoot_rpm = max(
            [0.0]
            + [
                direction * (item["measured_rpm"] - target)
                for item in segment
            ]
        )
        overshoot_percent = (
            overshoot_rpm / magnitude * 100.0 if magnitude > 0.0 else None
        )

        rise_time_10_90 = None
        time_10 = None
        time_90 = None
        settling_time = None
        if magnitude > 0.0:
            threshold_10 = previous_measured + delta * 0.1
            threshold_90 = previous_measured + delta * 0.9
            time_10 = _crossing_time(segment, step_time, threshold_10, direction)
            time_90 = _crossing_time(segment, step_time, threshold_90, direction)
            if time_10 is not None and time_90 is not None and time_90 >= time_10:
                rise_time_10_90 = time_90 - time_10

            for index, item in enumerate(segment):
                if all(
                    abs(later["measured_rpm"] - target) <= tolerance_rpm
                    for later in segment[index:]
                ):
                    settling_time = item["timestamp_s"] - step_time
                    break

        steps.append({
            "step": step_number,
            "timestamp_s": step_time,
            "start_measured_rpm": previous_measured,
            "target_rpm": target,
            "final_measured_rpm_median": final_rpm,
            "final_error_rpm": final_error,
            "settling_tolerance_fraction": tolerance_fraction,
            "settling_tolerance_rpm": tolerance_rpm,
            "rise_time_10_90_s": rise_time_10_90,
            "time_to_settle_s": settling_time,
            "overshoot_percent": overshoot_percent,
            "settled_within_observed_segment": settling_time is not None,
            "observed_until_s": segment[-1]["timestamp_s"],
            "observation_duration_s": segment[-1]["timestamp_s"] - step_time,
            "segment_ends_at_next_target_change": end_index < len(records),
        })

    source = Path(csv_path)
    return {
        "report_version": REPORT_VERSION,
        "analysis": "fan_rpm_step_response",
        "source": {
            "path": str(source),
            "sha256": sha256_file(source),
            "record_count": len(records),
            "first_timestamp_s": records[0]["timestamp_s"],
            "last_timestamp_s": records[-1]["timestamp_s"],
        },
        "steps": steps,
        "interpretation_limits": [
            "response metrics describe the supplied target/measured-RPM log only",
            "rise time is measured between interpolated 10% and 90% crossings",
            "settling means all remaining observed samples stay within the configured fraction of step magnitude",
            "a segment ending at another target change or end of capture may be too short to establish settling",
            "tach sampling cadence, filtering, pulses-per-revolution and timestamp synchronization limit the result",
            "this analysis does not establish safe RPM, electrical limits, thermal safety or acoustic pitch prominence",
        ],
    }


def write_json_report(
    report: dict[str, Any],
    output_path: str | Path,
    input_paths: Iterable[str | Path],
) -> None:
    """Atomically write JSON, refusing to overwrite any source input."""
    target = Path(output_path).resolve()
    for input_value in input_paths:
        source = Path(input_value).resolve()
        if target == source:
            raise ValueError(f"output path must not overwrite input file {source}")
    target.parent.mkdir(parents=True, exist_ok=True)
    rendered = json.dumps(report, indent=2, sort_keys=True, allow_nan=False) + "\n"
    temporary_name = None
    try:
        with tempfile.NamedTemporaryFile(
            "w", encoding="utf-8", newline="\n", dir=target.parent,
            prefix=target.name + ".", suffix=".tmp", delete=False,
        ) as handle:
            temporary_name = handle.name
            handle.write(rendered)
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(temporary_name, target)
    finally:
        if temporary_name and os.path.exists(temporary_name):
            os.unlink(temporary_name)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Analyze fan microphone WAV captures and timestamped RPM logs; no fan hardware is controlled."
    )
    subparsers = parser.add_subparsers(dest="command", required=True)

    spectrum = subparsers.add_parser(
        "spectrum",
        help="measure blade-pass fundamental and harmonic prominence in a PCM WAV capture",
    )
    spectrum.add_argument("--wav", required=True, help="uncompressed integer PCM WAV (mono/stereo)")
    spectrum.add_argument("--blade-count", required=True, type=int)
    speed = spectrum.add_mutually_exclusive_group(required=True)
    speed.add_argument("--rpm", type=float, help="constant operator-supplied RPM; not tach-measured")
    speed.add_argument("--rpm-log", help="CSV with timestamp_s,rpm; timestamps share WAV time zero")
    spectrum.add_argument("--fft-size", type=int, default=16384)
    spectrum.add_argument("--hop-ms", type=float, default=250.0)
    spectrum.add_argument("--search-band-hz", type=float, default=12.0)
    spectrum.add_argument("--harmonics", type=int, default=4)
    spectrum.add_argument("--output", help="optional JSON report path")

    modulation = subparsers.add_parser(
        "modulation",
        help="measure a microphone tone near a logged duty-modulation frequency with a fixed in-range PWM carrier",
    )
    modulation.add_argument("--wav", required=True, help="uncompressed integer PCM WAV (mono/stereo)")
    modulation.add_argument(
        "--log",
        required=True,
        help="CSV with timestamp_s,stimulus_hz,carrier_hz,duty_percent,duty_depth_percent,waveform",
    )
    modulation.add_argument("--fft-size", type=int, default=16384)
    modulation.add_argument("--hop-ms", type=float, default=100.0)
    modulation.add_argument("--search-band-hz", type=float, default=10.0)
    modulation.add_argument("--carrier-min-hz", type=float, default=21000.0)
    modulation.add_argument("--carrier-max-hz", type=float, default=28000.0)
    modulation.add_argument("--output", help="optional JSON report path")

    steps = subparsers.add_parser(
        "steps",
        help="measure RPM rise, settling and overshoot from target/measured tach CSV",
    )
    steps.add_argument("--csv", required=True, help="CSV with timestamp_s,target_rpm,measured_rpm")
    steps.add_argument("--settling-tolerance-percent", type=float, default=5.0)
    steps.add_argument("--output", help="optional JSON report path")
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        if args.command == "spectrum":
            report = analyze_spectrum(
                args.wav,
                blade_count=args.blade_count,
                rpm=args.rpm,
                rpm_log_path=args.rpm_log,
                fft_size=args.fft_size,
                hop_ms=args.hop_ms,
                search_band_hz=args.search_band_hz,
                harmonic_count=args.harmonics,
            )
            inputs = [args.wav] + ([args.rpm_log] if args.rpm_log else [])
        elif args.command == "steps":
            report = analyze_step_response(
                args.csv,
                settling_tolerance_fraction=args.settling_tolerance_percent / 100.0,
            )
            inputs = [args.csv]
        else:
            report = analyze_modulation_spectrum(
                args.wav,
                args.log,
                fft_size=args.fft_size,
                hop_ms=args.hop_ms,
                search_band_hz=args.search_band_hz,
                carrier_min_hz=args.carrier_min_hz,
                carrier_max_hz=args.carrier_max_hz,
            )
            inputs = [args.wav, args.log]
        if args.output:
            write_json_report(report, args.output, inputs)
        else:
            sys.stdout.write(json.dumps(report, indent=2, sort_keys=True, allow_nan=False) + "\n")
        return 0
    except (OSError, ValueError, ArithmeticError, csv.Error) as exc:
        parser.error(str(exc))
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
