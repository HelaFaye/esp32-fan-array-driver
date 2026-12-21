# Validation plan

## Current software test matrix

| Test layer | Verification | Claim allowed |
|---|---|---|
| Native C timing tests | Phase fractions, fan-count staggering helper, event queue ordering/capacity and MIDI pitch helpers | Deterministic portable timing math for tested inputs |
| Native C controller tests | Tach RPM from edge-index/timestamp delta, queue-drop accounting, startup/spin-up delay with multiple stable tach intervals, zero target, fixed-point PI, anti-windup, duty slew, optional phase wrap/blade-pitch guard and lead/lag correction direction, tach timeout/recovery, update watchdog, watchdog latch held across a new setpoint until a local clear, and bumpless retargeting of running/starting fans without clearing a tach timeout | Host-tested controller state machine; not fan tuning or physical safety |
| LEDC adapter build | Four independent low-speed timer/channel resources at 25 kHz and 10-bit; per-channel duty and frequency API | ESP-IDF LEDC API integration compiles; not PWM waveform verification |
| PCNT/GPIO tach build | Four PCNT units, falling-edge counts, 1,000 ns hardware glitch filter, 2,000 µs minimum timestamp edge interval and GPIO ISR timestamp queue | ESP-IDF peripheral integration compiles; not tach electrical validation |
| ESP-IDF build | ESP32-S3 image against ESP-IDF 5.5.6 | Firmware build compatibility |
| qemu_esp32 boot smoke | Firmware boots and reports output-disabled hub readiness | CPU/boot/log integration in the pinned emulator |
| qemu_esp32 controller fixture (`qemu/check_controller.py run`) | A controller-enabled build with the synthetic `qemu/sdkconfig.controller-fixture` profile (all targets 0 RPM) arms the control-task Task Watchdog, runs the control loop through four watchdog periods, and does not panic | Controller build, LEDC/tach init and Task Watchdog subscription in the pinned emulator. Not proof that the watchdog fires: see below |
| Physical LEDC measurement | Four fan PWM lines measured simultaneously at 25 kHz; duty resolution, jitter, reset state and buffer polarity checked | Actual PWM behavior on the selected carrier |
| Physical tach measurement | Compare timestamp-derived RPM and PCNT counts against independent tachometer; sweep speed and test filter/noise | Tachometer measurement accuracy for the tested fans |
| Phase/clock test | Capture timestamp offsets across two I2SPI-selected hubs; test local phase loop, SPI bus contention, request/response jitter, clock drift and master/lease loss; add dedicated FAN_SYNC capture if required | Measured timing error under the tested wired-bus and sync-line conditions |
| Acoustic A/B | Same fan model, RPM, mounting and microphone gain; compare unsynchronized, RPM-lock and phase profiles | Measured spectral difference for that test setup only |

## Emulator limitations

The pinned qemu_esp32 S3 model can boot the firmware and exercises some emulated peripheral paths, but it does not provide a validated LEDC waveform on output GPIO. QEMU boot success cannot validate 25 kHz PWM timing, 10-bit duty accuracy, 4-channel update skew, PCNT glitch filtering, GPIO ISR latency, tach wiring or fan response.

The pinned Espressif QEMU timer-group model applies `WDTCONFIG0` stage settings only when `CONF_UPDATE_EN` (bit 22) is written. ESP32-S3 has no such bit, and ESP-IDF's S3 HAL never sets it, so on the `esp32s3` machine the MWDT stages stay OFF and neither the Task Watchdog nor the interrupt watchdog can fire. The `hang` mode of `qemu/check_controller.py` (image built with `qemu/sdkconfig.controller-hang-fixture`) therefore fails on the pinned emulator and is not in CI. With a local QEMU build that applies every `WDTCONFIG0` write, it passed on 2026-12-21: the Task Watchdog reported `fan_rt_ctrl (CPU 1)` 1.0 s after the injected hang and panicked, and the `run` mode stayed clean.

The next emulator step is to add/validate LEDC and PCNT register/peripheral models with qtests and GPIO waveform/capture coverage. Until then, firmware-QEMU CI is a build-and-boot gate, not a waveform gate.

## Hardware gates

1. Identify the exact SuperMini manufacturer/revision and confirm the proposed GPIO4–7 / GPIO8–11 assignment by continuity.
2. Validate the 12 V carrier supply, PD contract, per-port protection, startup-current margin, power-good sequencing and common ground.
3. Verify fan Pin 4 PWM buffer topology/polarity and 5 V pull-up handling; ensure no 5 V path reaches the MCU.
4. Verify tach is open-collector/open-drain, pull up to 3.3 V, and measure the 100 Ω / 1 nF filtering effect.
5. Check 25.0 kHz LEDC frequency and duty at all four fan headers simultaneously, including reset/boot and duty transitions.
6. Compare PCNT aggregate counts and timestamp-qualified edge intervals against an external tachometer across the actual operating RPM range. Verify the 1,000 ns hardware filter and 2,000 µs software minimum-edge guard independently.
7. Tune startup duty, minimum stable RPM/duty, feed-forward, speed PI, duty slew and watchdog behavior on the chosen fans.
8. Enable the mechanical phase term only after measuring phase gain and confirming target blade pitch. Test two-pulse/revolution ambiguity on odd/even blade counts.
9. Add I2SPI timestamp exchange and clock discipline; measure inter-hub offset/drift/jitter with two hubs and the Master Router, including bus contention, long transactions, cable changes and lease expiry. Add the dedicated FAN_SYNC conductor if the software path cannot meet the phase budget.
10. Capture acoustic spectra using fixed mounting, position, gain, RPM and microphone conditions before making any tonal-noise claim.

No physical SuperMini/fan validation has been performed. A software fail-safe duty is not an independent hardware cutoff. QEMU cannot validate fan electrical safety or acoustic cancellation.
