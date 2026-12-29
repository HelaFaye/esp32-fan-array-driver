# Validation plan

## Current software test matrix

| Test layer | Verification | Claim allowed |
|---|---|---|
| Native C timing tests | Phase fractions, fan-count staggering helper, event queue ordering/capacity and MIDI pitch helpers | Deterministic portable timing math for tested inputs |
| Native C controller tests | Tach RPM from edge-index/timestamp delta, queue-drop accounting, startup/spin-up delay with multiple stable tach intervals, zero target, fixed-point PI (integral exact at the 1 ms loop: the remainder is carried between steps), anti-windup, duty slew, optional phase wrap/blade-pitch guard and lead/lag correction direction, tach timeout/recovery, update watchdog, watchdog latch held across a new setpoint until a local clear, opt-in automatic watchdog recovery after an on-schedule hold (hold restart on a further gap, no 0% stagger gap, bounded budget, default permanent latch), and bumpless retargeting of running/starting fans without clearing a tach timeout | Host-tested controller state machine; not fan tuning or physical safety |
| Controller parity with the MI50 twin (`tests/test_controller_parity.c`) | Replays the twin's generated trace (41 steps: two-interval startup and recovery qualification, sub-threshold reset, PI and slew, bumpless and zero-crossing retarget, tach timeout while running and during startup, watchdog latch surviving a setpoint, local clear). Status, target, measurement validity, saturation and tach times must match exactly; RPM within 0.5, duty and integral within 2 bp (observed 1.33 and 1.00 bp). Seven single-rule mutants and the pre-integral-fix controller all fail it | Firmware and twin controllers agree on this trace. Not fan tuning, hardware timing or the phase loop |
| LEDC adapter build | Four independent low-speed timer/channel resources at 25 kHz and 10-bit; per-channel duty and frequency API | ESP-IDF LEDC API integration compiles; not PWM waveform verification |
| PCNT/GPIO tach build | Four PCNT units, falling-edge counts, 1,000 ns hardware glitch filter, 2,000 µs minimum timestamp edge interval and GPIO ISR timestamp queue | ESP-IDF peripheral integration compiles; not tach electrical validation |
| ESP-IDF build | ESP32-S3 image against ESP-IDF 5.5.6 | Firmware build compatibility |
| qemu_esp32 boot smoke | Firmware boots, reports output-disabled hub readiness, and runs past the 5 s Task Watchdog timeout (Core 0 heartbeat at ≥10 s uptime) without a panic or assertion | CPU/boot/log integration in the pinned emulator, including no false watchdog trigger now that the emulator can fire one (patch 0045). The Core 1 controller task is not running in this output-disabled image; see the controller fixture rows |
| qemu_esp32 controller fixture (`qemu/check_controller.py`) | A controller-enabled build with the synthetic `qemu/sdkconfig.controller-fixture` profile (all targets 0 RPM) initializes LEDC and tach without errors, subscribes the Core 1 task to the Task Watchdog, keeps logging control status past the 5 s timeout, and does not panic | Controller build, LEDC/tach init, the duty-update path and the watchdog subscription and feed in the pinned emulator. Not PWM waveforms or fan response |
| qemu_esp32 controller hang (`qemu/check_controller.py … hang`) | The same fixture plus `qemu/sdkconfig.controller-hang-fixture`: 3 s into the loop the Core 1 task stops feeding the Task Watchdog; the watchdog reports `fan_rt_ctrl (CPU 1)` and the firmware panics | The Task Watchdog's detection and panic path in the emulator (needs qemu_esp32 patch 0045). Not what the PWM pins or fans do through the reset |
| Physical LEDC measurement | Four fan PWM lines measured simultaneously at 25 kHz; duty resolution, jitter, reset state and buffer polarity checked | Actual PWM behavior on the selected carrier |
| Physical tach measurement | Compare timestamp-derived RPM and PCNT counts against independent tachometer; sweep speed and test filter/noise | Tachometer measurement accuracy for the tested fans |
| Phase/clock test | Capture timestamp offsets across two I2SPI-selected hubs; test local phase loop, SPI bus contention, request/response jitter, clock drift and master/lease loss; add dedicated FAN_SYNC capture if required | Measured timing error under the tested wired-bus and sync-line conditions |
| Acoustic A/B | Same fan model, RPM, mounting and microphone gain; compare unsynchronized, RPM-lock and phase profiles | Measured spectral difference for that test setup only |

## Emulator limitations

The pinned qemu_esp32 S3 model can boot the firmware and exercises some emulated peripheral paths, but it does not provide a validated LEDC waveform on output GPIO. QEMU boot success cannot validate 25 kHz PWM timing, 10-bit duty accuracy, 4-channel update skew, PCNT glitch filtering, GPIO ISR latency, tach wiring or fan response.

Why qemu_esp32 before patch 0045 never fired the Task Watchdog (found 2026-12-21): its timer-group model (`hw/timer/esp_timg.c`) applies `WDTCONFIG0` stage settings only when `CONF_UPDATE_EN` (bit 22) is written. ESP32-S3 has no such bit (no `conf_update` field in ESP-IDF's S3 `timer_group_struct.h`), and the S3 `mwdt_ll.h` never sets it, so on the `esp32s3` machine every MWDT stage stays OFF and neither the Task Watchdog nor the interrupt watchdog can fire. With a local QEMU build that applies every `WDTCONFIG0` write, an injected hang of the Core 1 task produced `Task watchdog got triggered … fan_rt_ctrl (CPU 1)` and a panic, and the normal run stayed clean (that test used a 1 s timeout). Fixed in qemu_esp32 patch 0045 (HelaFaye/qemu_esp32#10, merged as `dbb1aaf`), which this repo pins from 2026-12-22; the hang check above runs in CI since then.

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
