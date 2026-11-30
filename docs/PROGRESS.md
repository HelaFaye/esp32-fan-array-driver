# Firmware project progress

_Last updated: 2026-11-30_

## Current baseline

- Repository: HelaFaye/esp32-fan-array-driver
- Reference board: ESP32-S3 SuperMini; exact clone/revision to be recorded before GPIO enable.
- Active branch: wip/fan-rpm-controller
- Starting commit: 7b0a2c7851483d3512dfb6eeb600cf081651aa2b
- Starting CI run: [46517170344 — successful](https://github.com/HelaFaye/esp32-fan-array-driver/actions/runs/46517170344)
- ESP-IDF baseline: 5.5.6
- Simulator reference: [MI50 fan-array digital twin](https://github.com/HelaFaye/mi50-duct_shroud-sim-/tree/wip/fan-array-digital-twin-architecture)

## Governing project direction

The original MI50 handoff defines this as a simulator-first engineering project. Firmware is downstream M6 integration work and must implement the simulator's model/interface contracts. The current firmware development is an explicitly owner-directed M6 substage; it does not supersede the simulator's priority or make hardware a prerequisite for the Python/browser simulator.

## M6 firmware substage — controller and tach capture

Current change set is committed on this branch; CI verification is pending:

- Added a hardware-independent fixed-point per-fan PI controller core.
- RPM is derived from MCPWM capture timestamps and edge-index deltas, not an assumed periodic software tick.
- The edge index advances in the ISR even when the bounded queue drops a record, so the next accepted interval accounts for lost observations.
- Each fan controller owns startup/activation delay, startup duty, startup qualification/timeout, normalized proportional/integral control, conditional anti-windup, fixed-point duty slew, tach timeout, recovery qualification and a control-update watchdog.
- Added ESP32-S3 MCPWM tach capture for four inputs: channels 0–2 on MCPWM group 0, channel 3 on group 1.
- ESP32-S3 ignores the requested MCPWM capture resolution; firmware queries the actual APB-derived resolution from ESP-IDF.
- Added a controller FreeRTOS task and duty-only comparator updates. This path does not repeatedly pulse the shared phase-sync input during ordinary RPM control.
- PWM, tach capture and closed-loop controller remain disabled by default. Missing fan tuning or board GPIO values will not silently fall back to guessed values.
- The first runtime profile assumes one common fan characterization/tuning set across four channels but permits distinct RPM targets and activation delays. Mixed fan models need per-channel profiles.
- The current MCPWM output rejects exact 0% and 100% duty. During activation delays the controller holds the characterized minimum-running duty; this stages target/boost activation, not electrical fan start. Actual electrical OFF and physical start staggering need a reviewed idle-level/polarity contract.
- Thermal inputs, independent hardware fault shutdown, remote communications, authenticated configuration and multi-hub clock synchronization are not implemented.

The portable controller test source was added to strict native C11 CI. A local strict build was run in the working session before the repository changes were split into commits; the integrated GitHub Actions result is pending.

## Transport architecture

Every hub is an autonomous local control/safety domain. Inter-hub coordination is supervisory and has three documented candidates: Wi-Fi/ESP-NOW, I2SPI-based wired messaging, and external SPI Ethernet plus PoE for larger fixed installations. None is selected or implemented. See MULTI_HUB_TRANSPORTS.md.

## Physical validation

No controller, capture or PWM path has been validated on a physical SuperMini/fan setup. Exact board revision, GPIO mapping, fan part numbers, tach pulses/revolution, PWM electrical specification, external signal conditioning, startup/minimum/fallback duties and measured PI tuning remain unconfirmed. A software watchdog/fallback request is not an independent hardware safety cutoff.

## Verification log

| Date | Change | Evidence |
|---|---|---|
| 2026-11-30 | Inspected firmware baseline and CI | Starting head 7b0a2c7; CI run 46517170344 passed |
| 2026-11-30 | Added fixed-point controller core and native test suite | Strict C11 test compile passed locally in working session; integrated CI pending |
| 2026-11-30 | Added four-channel ESP32-S3 MCPWM capture and controller task | ESP-IDF build/boot validation pending; no physical validation |
| 2026-11-30 | Recorded SuperMini board constraints and multi-hub transport options | Documentation only; no GPIO or transport choice frozen |
