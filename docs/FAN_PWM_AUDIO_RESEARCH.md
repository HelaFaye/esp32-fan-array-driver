# Fan audio through PWM: electrical interface and feasibility review

_Status: standards and manufacturer documentation reviewed; no audible-PWM fan compatibility or physical result established._  
_Research date: 2026-12-01_

## Decision

**Do not lower the carrier frequency on the current four-wire fan PWM output to an audible note frequency. Do not PWM the 12 V fan supply.** Keep the V1 four-wire control carrier at 25 kHz unless the exact fan manufacturer explicitly specifies another frequency.

The project can continue investigating fan-generated tones, but it must distinguish:

1. aerodynamic blade-pass frequency (BPF), controlled indirectly through RPM;
2. acoustic effects of changing the duty cycle of a standards-compliant PWM control signal;
3. low-frequency PWM applied to a fan control or supply input outside its documented operating envelope; and
4. direct electrical commutation of exposed motor phases using a purpose-designed motor driver.

These are different mechanisms. A four-wire fan's PWM input is a speed-command interface. Its carrier frequency is not documented as a command to excite the motor coils at that same frequency.

## 1. What the four-wire interface specifies

The Intel four-wire PWM fan specification (Revision 1.3, September 2005) defines the fan's Pin 4 control input as:

- target PWM frequency: 25 kHz;
- acceptable operational range: 21–28 kHz;
- maximum logic-low voltage: 0.8 V;
- maximum sourced current: 5 mA;
- maximum open-circuit voltage: 5.25 V.

It also defines fan RPM as a continuous, monotonic function of the PWM **duty cycle**. The spec does not define Pin 4 as an audio input or say that its carrier frequency directly determines coil excitation frequency.

Intel's Quiet System Technology PRM independently distinguishes low-frequency 10–94 Hz control options for some three-wire pulsed-power topologies from the 21–28 kHz requirement for four-wire fans.

Noctua's current microcontroller guide is explicit for its PWM fans: target 25 kHz, supported range 21–28 kHz, and operation outside that range may be unpredictable (wrong speed, full speed, or no rotation). Noctua also says not to modulate the fan's power line; it warns that doing so can damage the fan.

**Engineering interpretation:** changing a four-wire fan's Pin 4 carrier to 440 Hz is an out-of-spec experiment for a standard Intel-compatible fan unless that exact fan manufacturer documents support. It is not a verified method for commanding a 440 Hz motor-coil tone.

## 2. What the MAX31760 does and does not establish

Analog Devices' MAX31760 datasheet lists 25 kHz, 1.5 kHz and 150 Hz PWM output choices for its four-wire fan-control mode. The same datasheet explicitly says that 25 kHz should be used for four-wire fans unless the fan manufacturer recommends otherwise.

The datasheet separately documents a three-wire **supply-modulation** mode at 33 Hz. It warns that supply switching can create audible transients and can modulate the tachometer signal.

This shows that a particular fan controller can generate several frequencies and that supply modulation can create audible artifacts. It does **not** establish that arbitrary four-wire fans accept 150 Hz or 1.5 kHz, nor that those frequencies make the fan produce a stable musical pitch. A controller's selectable output frequencies are not a substitute for the fan manufacturer's input specification.

The 33 Hz three-wire supply-modulation circuit is not the same electrical topology as the V1 four-wire hub. It is also not an acceptable workaround for Noctua fans, whose documentation prohibits PWM on the supply rail.

## 3. Candidate fan compatibility inventory

The following is a documentation status table, not an assertion that any candidate has been tested for singing.

| Candidate family/model | Published interface evidence found | Audible-frequency carrier status |
|---|---|---|
| Noctua NF-A12x25 PWM / HS / G2 | Noctua four-wire PWM guide specifies 21–28 kHz; the G2 uses the standard four-wire control interface | **No-go** outside the documented range; no supply modulation |
| Noctua NF-A14 PWM / NF-A14x25 G2 | Noctua four-wire PWM guide specifies 21–28 kHz | **No-go** outside the documented range; no supply modulation |
| ARCTIC P8 Slim PWM PST | Four-pin PWM connector and motherboard PWM speed control documented; no alternate audible-frequency input range found in the published manual/spec sheet reviewed | **Unknown; not approved** for out-of-range carrier |
| ARCTIC P8 Max / P9 Max / P12 Max / P14 Max | Four-wire PWM products and performance documents exist; no manufacturer statement authorizing audio-range carrier found in the sources reviewed | **Unknown; not approved** for out-of-range carrier |
| Delta PFB0924DHEP0 | Product data describes PWM control and specifies a preferred 25 kHz control signal | Keep at the documented carrier; no audio-frequency approval found |
| AVC BA10033B12H | Exact suffix, interface details and electrical rating still need confirmation against the physical fan label | **Unresolved**; do not infer input compatibility from the reseller listing |

Lack of a published frequency limit is not evidence that an audio-range carrier is permitted. For ARCTIC candidates, retain 25 kHz until ARCTIC confirms an alternate range for the exact part number in writing.

## 4. A safer experimental hypothesis: duty modulation with a fixed carrier

A separate experiment may be worth investigating: **keep the PWM carrier fixed at 25 kHz, but vary the commanded duty cycle at an audio-rate modulation frequency**.

For example, the PWM carrier remains 25 kHz while the duty-cycle command is varied slowly around a fixed operating point at a selected modulation frequency. This is not the same as changing the carrier to 440 Hz.

This is still an unvalidated dynamic use of the speed-command input. The interface specifications define static/dynamic speed response to duty but do not guarantee a flat or predictable acoustic response at audio modulation rates. The fan's internal controller may filter or average the duty changes; the rotor's inertia may suppress RPM motion; or the modulation may create sidebands, vibration, speed ripple, or no useful tone.

This hypothesis should therefore be tested on a single non-critical bench fan, never on a fan responsible for protecting an operating GPU. Keep the documented carrier frequency, use a separately current-limited and protected 12 V supply, retain tach monitoring, and stop on unexpected speed, tach loss, abnormal current, heating, or vibration. Begin only after the exact fan's normal 25 kHz operation and RPM envelope have been established.

The measurement must log, on a shared time base:

- exact fan manufacturer, model and revision;
- PWM carrier frequency measured at Pin 4;
- commanded duty-cycle baseline and modulation depth;
- duty modulation frequency and waveform;
- tach-derived RPM;
- supply voltage and current;
- microphone WAV, calibration, position and gain;
- fan temperature and the physical airflow/shroud configuration.

A detected microphone peak at the modulation frequency would be evidence of a tonal response in that one tested configuration, not proof of a general fan capability. Repeat at several operating points and on more than one sample before adopting a profile.

## 5. Direct coil drive is a different project

A standard four-wire fan contains its own brushless-motor control electronics. Directly exciting motor phases would require a motor with accessible phase connections, a suitable three-phase driver, rotor-position/commutation strategy, current limiting, and a separately validated thermal/fault-control path.

That is not accomplished by applying an audio waveform to the standard four-wire PWM input or by driving motor wires from ESP32 GPIOs. It would be a different hardware architecture and should not be attempted on the current fan hub.

## 6. Current firmware implications

The current ESP32-S3 V1 path uses one LEDC timer/channel per fan at a 25 kHz carrier and 10-bit duty. The 1 kHz controller task updates RPM control; it is not an audio-rate waveform engine. Firmware output remains disabled by default.

No firmware carrier-frequency change is justified by the documentation reviewed here. Keep the fixed 25 kHz carrier and existing cooling-first arbitration. Do not add a selectable audible-frequency carrier to the normal fan profile.

The host tool `tools/fan_audio_capture.py` now measures BPF/harmonics, RPM step response, and microphone peaks against a synchronized fixed-carrier duty-modulation stimulus log. Its `modulation` command checks the logged carrier against a configurable supported range and excludes FFT windows crossing a setting change. It does not generate PWM, control hardware, establish causality, or prove a fan safe for rapid duty changes.

## 7. Recommended work sequence

1. **Preserve the known-good interface:** verify 25 kHz PWM and tach electrical levels on the selected carrier/fan pair with a scope or logic analyzer.
2. **Establish a baseline:** record microphone spectrum, RPM, current and temperature at fixed 25 kHz carrier and fixed duty after the fan reaches steady state.
3. **Qualify the exact candidate:** seek written manufacturer confirmation before testing a carrier outside 21–28 kHz. Do not treat a controller IC's optional frequency setting as authorization.
4. **Test fixed-carrier duty modulation only on a non-critical bench fan:** use a bounded test protocol and synchronized capture. This remains experimental, not a firmware feature.
5. **Compare the result against BPF:** determine whether a tonal peak follows duty modulation frequency, RPM/BPF, or neither.
6. **Only then design a hardware/firmware mode:** preserve 25 kHz carrier, keep the RPM loop as sole hardware owner, add a bounded modulation request path and thermal/fault arbitration, and prove it with physical captures.
7. If fixed-carrier duty modulation cannot produce repeatable tones, retain BPF pitch synthesis or evaluate a separate motor/actuator architecture.

## Sources

1. Intel, *4-Wire Pulse Width Modulation (PWM) Controlled Fans Specification*, September 2005, Revision 1.3, especially sections 2.1.4 and 3.3. [Document copy](https://www.mikrocontroller.net/attachment/625147/intel-4wire-pwm-fans-specs.pdf).
2. Intel, *Quiet System Technology 2.0 Programmer's Reference Manual*, February 2010, signal frequency table and four-wire/three-wire distinction. [PDF](https://www.intel.com/content/dam/develop/external/us/en/documents/intel-qst-programmers-reference-manual.pdf).
3. Noctua, *Microcontroller guide: PWM setup and RPM monitoring*. [Official FAQ](https://www.noctua.at/en/support/faqs/microcontroller-guide-pwm-setup-and-rpm-monitoring).
4. Noctua, *PWM specifications white paper*. [Official PDF](https://cdn.noctua.at/media/Noctua_PWM_specifications_white_paper.pdf).
5. Analog Devices, *MAX31760 Precision Fan-Speed Controller with Nonvolatile Lookup Table*, Rev. 1, especially pp. 10 and 13. [Datasheet](https://www.analog.com/media/en/technical-documentation/data-sheets/max31760.pdf).
6. ARCTIC, *P8 Slim PWM PST* product documentation and specification. [Manual](https://support.arctic.de/en/p8-slim-pwm-pst) · [Specification PDF](https://www.arctic.de/media/c7/68/77/1717150129/Spec_Sheet_P8_Slim_PWM_PST_EN.pdf).
7. Delta, *PFB0924DHEP0* product information. [Product page](https://www.delta-fan.com/pfb0924dhep0.html).
