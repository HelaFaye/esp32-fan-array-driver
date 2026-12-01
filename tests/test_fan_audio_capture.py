from __future__ import annotations

import csv
import json
import math
import struct
import tempfile
import unittest
import wave
from pathlib import Path

from tools.fan_audio_capture import (
    analyze_modulation_spectrum,
    analyze_spectrum,
    analyze_step_response,
    interpolate_rpm,
    main,
    read_pcm_wav,
    read_rpm_log,
    spectrum_magnitudes,
    write_json_report,
)


class FanAudioCaptureTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)

    def tearDown(self) -> None:
        self.temp.cleanup()

    def write_wav(
        self,
        path: Path,
        *,
        frequency_hz: float = 196.0,
        sample_rate_hz: int = 8192,
        duration_s: float = 1.0,
        channels: int = 1,
        sample_width: int = 2,
        amplitude: float = 0.5,
    ) -> None:
        frame_count = int(sample_rate_hz * duration_s)
        samples = []
        for index in range(frame_count):
            value = amplitude * math.sin(2.0 * math.pi * frequency_hz * index / sample_rate_hz)
            if sample_width == 2:
                encoded = struct.pack("<h", round(value * 32767))
            elif sample_width == 3:
                integer = round(value * 8388607)
                if integer < 0:
                    integer += 1 << 24
                encoded = bytes((integer & 0xFF, (integer >> 8) & 0xFF, (integer >> 16) & 0xFF))
            else:
                raise AssertionError("test helper supports 16-bit and 24-bit PCM")
            samples.append(encoded * channels)
        with wave.open(str(path), "wb") as handle:
            handle.setnchannels(channels)
            handle.setsampwidth(sample_width)
            handle.setframerate(sample_rate_hz)
            handle.writeframes(b"".join(samples))

    def write_rpm_log(self, path: Path, rows: list[tuple[float, float]]) -> None:
        with path.open("w", newline="", encoding="utf-8") as handle:
            writer = csv.writer(handle)
            writer.writerow(["timestamp_s", "rpm"])
            writer.writerows(rows)

    def write_modulation_log(self, path: Path, rows: list[tuple[float, float, float, float, float, str]]) -> None:
        with path.open("w", newline="", encoding="utf-8") as handle:
            writer = csv.writer(handle)
            writer.writerow([
                "timestamp_s", "stimulus_hz", "carrier_hz",
                "duty_percent", "duty_depth_percent", "waveform",
            ])
            writer.writerows(rows)

    def write_step_log(self, path: Path, rows: list[tuple[float, float, float]]) -> None:
        with path.open("w", newline="", encoding="utf-8") as handle:
            writer = csv.writer(handle)
            writer.writerow(["timestamp_s", "target_rpm", "measured_rpm"])
            writer.writerows(rows)

    def test_spectrum_finds_fundamental_and_harmonic_in_stereo_pcm(self):
        path = self.root / "fan.wav"
        sample_rate = 8192
        duration = 2.0
        frame_count = int(sample_rate * duration)
        raw = bytearray()
        for index in range(frame_count):
            time_s = index / sample_rate
            value = (
                0.35 * math.sin(2 * math.pi * 196.0 * time_s)
                + 0.12 * math.sin(2 * math.pi * 392.0 * time_s)
            )
            encoded = struct.pack("<h", round(value * 32767))
            raw.extend(encoded)
            raw.extend(struct.pack("<h", 0))
        with wave.open(str(path), "wb") as handle:
            handle.setnchannels(2)
            handle.setsampwidth(2)
            handle.setframerate(sample_rate)
            handle.writeframes(bytes(raw))

        report = analyze_spectrum(
            path, blade_count=7, rpm=1680.0, fft_size=4096,
            hop_ms=250, search_band_hz=4, harmonic_count=2,
        )
        self.assertEqual(report["capture"]["channels"], 2)
        self.assertEqual(report["capture"]["bits_per_sample"], 16)
        self.assertEqual(len(report["windows"]), 7)
        first = report["windows"][0]
        self.assertAlmostEqual(first["expected_bpf_hz"], 196.0)
        self.assertAlmostEqual(first["fundamental"]["peak_frequency_hz"], 196.0)
        self.assertGreater(first["fundamental"]["prominence_db"], 10.0)
        self.assertAlmostEqual(first["harmonics"][1]["peak_frequency_hz"], 392.0)

    def test_stereo_and_24_bit_pcm_are_decoded_without_channel_overflow(self):
        path = self.root / "fan-24bit.wav"
        self.write_wav(path, channels=2, sample_width=3)
        metadata, samples = read_pcm_wav(path)
        self.assertEqual(metadata["bits_per_sample"], 24)
        self.assertEqual(len(samples), 8192)
        self.assertLessEqual(max(abs(value) for value in samples), 1.0)

    def test_rpm_log_interpolates_inside_recorded_time_range(self):
        path = self.root / "rpm.csv"
        self.write_rpm_log(path, [(0.0, 1600.0), (1.0, 1800.0)])
        samples = read_rpm_log(path)
        self.assertAlmostEqual(interpolate_rpm(samples, 0.25), 1650.0)
        self.assertAlmostEqual(interpolate_rpm(samples, 1.0), 1800.0)
        with self.assertRaisesRegex(ValueError, "extrapolation is disabled"):
            interpolate_rpm(samples, 1.01)

    def test_spectrum_uses_tach_log_and_refuses_time_extrapolation(self):
        wav_path = self.root / "fan.wav"
        rpm_path = self.root / "rpm.csv"
        self.write_wav(wav_path, duration_s=1.0)
        self.write_rpm_log(rpm_path, [(0.0, 1600.0), (1.0, 1800.0)])
        report = analyze_spectrum(
            wav_path, blade_count=7, rpm_log_path=rpm_path,
            fft_size=4096, hop_ms=250, search_band_hz=10,
        )
        self.assertEqual(report["fan"]["rpm_basis"]["type"], "timestamped_tach_log")
        self.assertAlmostEqual(report["windows"][0]["rpm"], 1650.0, places=1)
        self.write_rpm_log(rpm_path, [(0.3, 1600.0), (1.0, 1800.0)])
        with self.assertRaisesRegex(ValueError, "outside RPM log range"):
            analyze_spectrum(
                wav_path, blade_count=7, rpm_log_path=rpm_path,
                fft_size=4096, hop_ms=250, search_band_hz=10,
            )

    def test_modulation_spectrum_measures_tone_with_fixed_in_range_carrier(self):
        wav_path = self.root / "modulation.wav"
        log_path = self.root / "modulation.csv"
        self.write_wav(wav_path, frequency_hz=440.0, duration_s=2.0)
        self.write_modulation_log(log_path, [
            (0.0, 440.0, 25000.0, 50.0, 1.0, "sine"),
            (2.0, 440.0, 25000.0, 50.0, 1.0, "sine"),
        ])
        report = analyze_modulation_spectrum(
            wav_path, log_path, fft_size=4096, hop_ms=250.0, search_band_hz=4.0,
        )
        self.assertEqual(report["analysis"], "fan_duty_modulation_tone_spectrum")
        self.assertGreater(report["window_counts"]["measured"], 0)
        measured = next(window for window in report["windows"] if window["status"] == "measured")
        self.assertEqual(measured["carrier_hz"], 25000.0)
        self.assertEqual(measured["duty_depth_percent"], 1.0)
        self.assertAlmostEqual(measured["measurement"]["peak_frequency_hz"], 440.0)
        self.assertGreater(measured["measurement"]["prominence_db"], 10.0)

    def test_modulation_rejects_out_of_range_carrier(self):
        wav_path = self.root / "modulation.wav"
        log_path = self.root / "modulation.csv"
        self.write_wav(wav_path, frequency_hz=440.0, duration_s=1.0)
        self.write_modulation_log(log_path, [
            (0.0, 440.0, 440.0, 50.0, 1.0, "sine"),
            (1.0, 440.0, 440.0, 50.0, 1.0, "sine"),
        ])
        with self.assertRaisesRegex(ValueError, "out-of-range carrier experiments are not analyzed"):
            analyze_modulation_spectrum(wav_path, log_path, fft_size=4096)

    def test_modulation_excludes_windows_crossing_stimulus_step(self):
        wav_path = self.root / "modulation.wav"
        log_path = self.root / "modulation.csv"
        self.write_wav(wav_path, frequency_hz=440.0, duration_s=3.0)
        self.write_modulation_log(log_path, [
            (0.0, 440.0, 25000.0, 50.0, 1.0, "sine"),
            (1.5, 660.0, 25000.0, 50.0, 1.0, "sine"),
            (3.0, 660.0, 25000.0, 50.0, 1.0, "sine"),
        ])
        report = analyze_modulation_spectrum(
            wav_path, log_path, fft_size=4096, hop_ms=250.0,
        )
        self.assertGreater(report["window_counts"]["transition_excluded"], 0)
        self.assertTrue(
            all(
                window["status"] == "transition_window_excluded"
                for window in report["windows"]
                if 1.25 <= window["start_s"] < 1.5
            )
        )

    def test_modulation_log_refuses_time_extrapolation(self):
        wav_path = self.root / "modulation.wav"
        log_path = self.root / "modulation.csv"
        self.write_wav(wav_path, frequency_hz=440.0, duration_s=1.0)
        self.write_modulation_log(log_path, [
            (0.0, 440.0, 25000.0, 50.0, 1.0, "sine"),
            (0.25, 440.0, 25000.0, 50.0, 1.0, "sine"),
        ])
        with self.assertRaisesRegex(ValueError, "extrapolation is disabled"):
            analyze_modulation_spectrum(wav_path, log_path, fft_size=4096)

    def test_modulation_cli_writes_json_report(self):
        wav_path = self.root / "modulation.wav"
        log_path = self.root / "modulation.csv"
        output = self.root / "modulation-report.json"
        self.write_wav(wav_path, frequency_hz=440.0, duration_s=1.0)
        self.write_modulation_log(log_path, [
            (0.0, 440.0, 25000.0, 50.0, 1.0, "sine"),
            (1.0, 440.0, 25000.0, 50.0, 1.0, "sine"),
        ])
        result = main([
            "modulation", "--wav", str(wav_path), "--log", str(log_path),
            "--fft-size", "4096", "--output", str(output),
        ])
        self.assertEqual(result, 0)
        report = json.loads(output.read_text(encoding="utf-8"))
        self.assertEqual(report["analysis"], "fan_duty_modulation_tone_spectrum")

    def test_invalid_fft_size_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "power of two"):
            spectrum_magnitudes([0.0] * 3000)

    def test_step_response_reports_rise_settling_and_overshoot(self):
        path = self.root / "steps.csv"
        self.write_step_log(path, [
            (0.0, 1000.0, 1000.0),
            (1.0, 1000.0, 1000.0),
            (2.0, 2000.0, 1000.0),
            (2.1, 2000.0, 1200.0),
            (2.2, 2000.0, 1500.0),
            (2.3, 2000.0, 1900.0),
            (2.4, 2000.0, 2051.0),
            (2.5, 2000.0, 2000.0),
            (2.6, 2000.0, 2000.0),
            (2.7, 1000.0, 2000.0),
            (2.8, 1000.0, 1800.0),
            (2.9, 1000.0, 1500.0),
            (3.0, 1000.0, 1100.0),
            (3.1, 1000.0, 949.0),
            (3.2, 1000.0, 1000.0),
            (3.3, 1000.0, 1000.0),
        ])
        report = analyze_step_response(path)
        self.assertEqual(len(report["steps"]), 2)
        rising, falling = report["steps"]
        self.assertAlmostEqual(rising["rise_time_10_90_s"], 0.25, places=6)
        self.assertAlmostEqual(rising["time_to_settle_s"], 0.5, places=6)
        self.assertAlmostEqual(rising["overshoot_percent"], 5.1, places=6)
        self.assertTrue(rising["settled_within_observed_segment"])
        self.assertTrue(rising["segment_ends_at_next_target_change"])
        self.assertAlmostEqual(falling["rise_time_10_90_s"], 0.25, places=6)
        self.assertAlmostEqual(falling["time_to_settle_s"], 0.5, places=6)
        self.assertEqual(falling["final_error_rpm"], 0.0)

    def test_unsettled_and_no_step_logs_are_not_misreported(self):
        path = self.root / "steps.csv"
        self.write_step_log(path, [
            (0.0, 1000.0, 1000.0),
            (1.0, 2000.0, 1000.0),
            (1.1, 2000.0, 1200.0),
            (1.2, 2000.0, 1500.0),
        ])
        result = analyze_step_response(path)
        self.assertFalse(result["steps"][0]["settled_within_observed_segment"])
        self.assertIsNone(result["steps"][0]["time_to_settle_s"])
        self.write_step_log(path, [
            (0.0, 1000.0, 1000.0),
            (1.0, 1000.0, 1000.0),
            (2.0, 1000.0, 1000.0),
        ])
        with self.assertRaisesRegex(ValueError, "no target_rpm transitions"):
            analyze_step_response(path)

    def test_invalid_tach_log_order_and_zero_rpm_are_rejected(self):
        path = self.root / "rpm.csv"
        self.write_rpm_log(path, [(0.0, 1000.0), (0.0, 1100.0)])
        with self.assertRaisesRegex(ValueError, "strictly increasing"):
            read_rpm_log(path)
        self.write_rpm_log(path, [(0.0, 1000.0), (1.0, 0.0)])
        with self.assertRaisesRegex(ValueError, "greater than zero"):
            read_rpm_log(path)

    def test_report_writer_refuses_to_overwrite_source(self):
        source = self.root / "source.csv"
        source.write_text("keep me\n", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "must not overwrite input"):
            write_json_report({"ok": True}, source, [source])
        self.assertEqual(source.read_text(encoding="utf-8"), "keep me\n")

    def test_cli_writes_json_report(self):
        path = self.root / "fan.wav"
        output = self.root / "report.json"
        self.write_wav(path, duration_s=1.0)
        result = main([
            "spectrum", "--wav", str(path), "--blade-count", "7",
            "--rpm", "1680", "--fft-size", "4096", "--output", str(output),
        ])
        self.assertEqual(result, 0)
        report = json.loads(output.read_text(encoding="utf-8"))
        self.assertEqual(report["analysis"], "fan_bpf_spectrum")


if __name__ == "__main__":
    unittest.main()
