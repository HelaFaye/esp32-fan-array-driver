# Four-port V1 fan controller firmware

**Reference target:** ESP32-S3 SuperMini  
**SDK:** ESP-IDF 5.5.6  
**Current implementation branch:** `wip/fan-rpm-controller`  
**Firmware implementation:** `main/app_main.c`, `components/fan_ledc`, `components/fan_tach`, `components/fan_controller`

## 1. Real-time partition

The original plan separates the two ESP32-S3 cores:
- Core 0 is reserved for the future fan-hub SPI-slave protocol, USB-C commands, I2SPI command leases, NVS fan curves and temperature/sensor housekeeping.
- Core 1 runs the real-time fan controller and tach edge processing.

The current application pins its controller task to Core 1. The GPIO interrupt service is installed from that task so its interrupt service is allocated to the same core during initialization. The Core 1 loop does no console logging and no PCNT driver calls. Once a second it copies its outputs, LEDC duties and error counters into a shared snapshot inside a short critical section. Core 0 checks for a new snapshot every 100 ms and logs the `FAN_CONTROL`, `PCNT_1S` and error lines, reading and clearing the PCNT counters itself. Loop errors (controller time error, LEDC update and fallback failures) are counted, not logged per iteration, and Core 0 reports each increase. Core 0 also logs `FAN_HUB_HEARTBEAT` every 5 s; the future fan-hub SPI-slave protocol and host/curve/sensor work belong there too.

The intended controller period is 1 ms (1 kHz). `sdkconfig.defaults` requests a 1 kHz FreeRTOS tick; the application uses `vTaskDelayUntil`. This is the scheduling target, not a measured worst-case execution/jitter guarantee. Core affinity and hardware offload reduce contention but do not prove zero interrupt latency.

## 2. Four independent LEDC PWM outputs

The V1 maps GPIO4–7 to four fan PWM signals. Each fan uses its own LEDC low-speed timer and channel:
- carrier frequency: 25,000 Hz;
- duty resolution: 10 bits (0–1023);
- clock source: APB;
- initial duty: zero; and
- runtime duty: one independent 10-bit request per fan.

This allocation fits the ESP32-S3's four LEDC timers and eight channels. The timers are independent so the later motor-coil acoustic profile can vary a fan's carrier without retuning every other port. The V1 cooling mode is 25 kHz; audible-carrier modes are not implemented. See Espressif's [ESP-IDF v5.5 LEDC documentation](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/api-reference/peripherals/ledc.html).

The controller represents duty in basis points (0–10000); the hardware adapter converts the request to 10-bit counts. LEDC channel updates take effect on the next PWM cycle. The four writes are sequential software API calls, not a proven simultaneous four-channel latch. A synchronized multi-channel PWM commit is not currently claimed.

The LEDC output is a logic signal. The carrier PCB must buffer it through the reviewed open-drain interface (the handoff proposes an SN74LVC07A class buffer) so the fan header's 5 V pull-up cannot back-feed the ESP32 GPIO. Verify output polarity with the exact circuit.

## 3. PCNT pulse counting plus GPIO edge timestamping

V1 maps GPIO8–11 to four fan tach inputs. The ESP32-S3 has four PCNT units, so the driver allocates one unit per fan. Each unit:
- counts falling edges;
- holds on rising edges;
- uses a 1,000 ns default hardware glitch filter (Kconfig configurable); and
- is read and cleared periodically for aggregate pulse-count diagnostics.

A separate GPIO negative-edge ISR timestamps accepted tach edges with `esp_timer_get_time()` and enqueues `{channel, edge_index, timestamp_us}` to a bounded FreeRTOS queue. Two filtering stages are deliberately distinct:
- the PCNT hardware glitch filter rejects electrical pulses shorter than its configured 1,000 ns threshold;
- the timestamp ISR applies a minimum edge interval of 2,000 µs by default, matching the original handoff's software guard against implausible tach rates (15,000 RPM at two pulses/revolution).

The ISR edge index advances before queue insertion, even if the queue is full. That lets the RPM estimator use the edge-index delta to account for tach events whose timestamps were dropped from the queue. Edges rejected by the 2 ms timestamp guard do not enter the timestamp sequence. PCNT aggregate counts can therefore differ from accepted timestamp events; PCNT counts are diagnostic and are not substituted for the per-edge timestamp stream used by speed/phase feedback.

The controller derives RPM from:

`RPM = (60,000,000 × Δedge_count) / (PPR × Δt_us)`

where PPR is the characterized tach pulses per revolution. The V1 handoff uses two pulses/revolution as a provisional assumption only; confirm the actual value from each exact fan datasheet and bench capture before enabling RPM or phase control.

The planned tach interface is open-collector with a 10 kΩ pull-up to 3.3 V, 100 Ω series resistance and 1 nF local filter. Confirm the actual fan output topology and voltage first; never pull a tach GPIO up to 5 V or 12 V.

## 4. Per-fan state machine and speed PI

Each port has its own `fan_controller_t` and can have its own target RPM and spin-up delay. The current tuning profile (minimum/maximum RPM, PPR, startup/minimum/fallback duty, feed-forward duty and speed gains) is shared across the four ports; the V1 configuration is therefore intended for four identical fan models. Mixed models require per-channel characterization and profile support.

State transitions include:
- **OFF:** target RPM is zero or the fan's stagger slot has not started; LEDC duty is zero.
- **STARTING:** apply the characterized startup duty, require at least two successive valid tach RPM intervals at/above minimum stable RPM, then satisfy the configured hold measured from the first qualifying interval. A below-minimum interval resets qualification; stale tach after spin-up detection enters tach timeout.
- **RUNNING:** fixed-point PI speed regulation with conditional integral anti-windup and duty slew limiting.
- **RECOVERING:** after tach feedback returns, apply startup duty, require at least two successive valid intervals at/above minimum stable RPM, then satisfy the recovery hold measured from the first qualifying interval. A dip or stale tach resets/fails recovery.
- **TACH_TIMEOUT:** apply the configured local fallback duty request.
- **WATCHDOG:** latch the configured fallback request if the control task misses its update deadline by more than the configured watchdog interval.

Changing the target of an active fan (any nonzero target to another nonzero target) is bumpless: state, duty, integral, tach baseline, startup qualification and a pending stagger slot are kept, and the PI loop with its duty slew limit moves to the new target. The phase error is invalidated until the next tach edge. A setpoint does not clear a tach timeout, which recovers only on tach edges. Only a change from or to zero restarts the startup sequence. While the watchdog is latched, a setpoint is stored but does not clear the latch or leave the fallback output; only the local `fan_controller_clear_watchdog()` call clears it and restarts the startup sequence. No remote command path calls it. Optional automatic recovery (`CONFIG_FAN_CONTROLLER_WATCHDOG_RECOVERY_HOLD_MS` and `CONFIG_FAN_CONTROLLER_WATCHDOG_MAX_AUTO_RECOVERIES`, both 0 by default, which keeps the latch until reset) clears the latch once the step has run on schedule for the hold. Any further update gap restarts the hold. Recovery then restarts startup without the stagger slot, so the output goes from the fallback duty straight to the startup duty with no 0% gap. After the per-boot budget is used up, a further latch stays until reset; the local clear still works.

The controller watchdog only runs when the loop does, so it covers stalls that end. A hang that never ends is covered by the ESP-IDF Task Watchdog. The Core 1 task subscribes once its init succeeds and feeds it every loop, and `CONFIG_ESP_TASK_WDT_PANIC=y` makes a timeout (ESP-IDF default 5 s) reset the chip rather than leave LEDC at its last duty. Stalls under the task-watchdog timeout are left to the controller watchdog; longer ones reset. A starved idle task on either core now also resets. What the PWM pins and fans do through that reset is unmeasured and depends on the carrier's buffer and pull resistors (issue #5). The fallback duty is only a software output request. An independent hardware fault/power cutoff and thermal overrides remain unimplemented.

## 5. Mechanical phase controller

The optional phase term is separate from the speed PI. For a configured blade count, target phase and non-zero phase gain, each tach timestamp is evaluated modulo the tach half-revolution period. The error is wrapped around the half-period boundary. A positive error means the observed tach edge arrived later than its target time (the fan is lagging), so the phase term increases the speed request. A negative error means the fan is leading, so the phase term decreases the speed request. The direction is covered by native regression tests.

Because a two-pulse/revolution tach signal has a 180-degree mechanical ambiguity, the configured phase target is restricted to:

`0 ≤ phase ≤ 180° / blade_count`

For seven blades this is approximately 25.7 degrees. This preserves the handoff's odd-blade half-pitch constraint; it does not prove acoustic cancellation.

Phase control defaults off: blade count and phase gain default to zero. The gain must be measured and tuned on the actual fan. The current phase timestamps use the hub's local `esp_timer_get_time()`; cross-hub phase alignment requires the planned Core 0 synchronized-time mapping from the Master Router. The local phase term alone does not synchronize two hubs.

## 6. Configuration is fail-closed

PWM output, tach capture and closed-loop control are disabled by default. The target board pin map and fan profile must be explicitly reviewed. Required controller tuning values default to zero; enabling control without a valid profile causes controller initialization to reject the configuration rather than selecting made-up duty or gain values.

The initial profile still needs:
- exact SuperMini revision and continuity-verified GPIO map;
- fan model and tach PPR;
- fan PWM carrier and electrical/polarity requirements;
- startup duty and minimum stable RPM/duty;
- feed-forward duty and PI speed gains;
- phase gain and speed gate, if phase mode is desired; and
- tach fallback duty and its electrical/thermal rationale.

## 7. Not yet implemented

The current firmware increment does not yet implement:
- Core 0 fan-hub SPI-slave protocol and request/response codec;
- Master Router S3 I2SPI I2C-selection + SPI-host transport and ESP32-C5 5 GHz network/UI co-processor;
- selector-node firmware/hardware and multi-chain address/one-hot management;
- I2SPI fan-hub application protocol, finite command leases, hub discovery and clock-offset exchange;
- dedicated FAN_SYNC hardware line for precision cross-hub phase alignment;
- optional ESP-NOW management/coordination transport for wireless deployments;
- USB-C CDC/WebHID command protocol;
- NVS curve storage, TMP102/NTC acquisition or standalone temperature-curve failover;
- acoustic dithering, MIDI voice allocation, motor-coil PWM and audio/cooling arbitration;
- eight-port V2 hardware, 64-fan operation or PoE/Ethernet; and
- physical fan, phase-lock, current, EMC, thermal or acoustic validation.

## 8. Verification boundary

Native C tests exercise tach-derived RPM, queue-drop edge accounting, startup/stagger/off states, multiple-interval stable-RPM qualification, fixed-point PI, anti-windup, phase wrap/blade-pitch bounds, phase correction direction, tach timeout/recovery and the controller watchdog. CI also builds the ESP32-S3 firmware and boots it in qemu_esp32 with outputs disabled.

The current qemu_esp32 ESP32-S3 model does not emit LEDC PWM waveforms on output GPIO. Its I2SPI selection model also does not yet expose a fan-hub SPI application endpoint. A successful boot is therefore only firmware integration evidence; it cannot verify 25 kHz duty, fan-hub SPI commands, the fan buffer, tach edges, phase convergence, fan response or acoustic results.
