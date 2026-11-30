# I2SPI integration for fan endpoints

_Status: adaptation plan; not a claim that existing I2SPI firmware already controls fans._

## What is reused

The SlimeVR I2SPI v3 design separates selection from data:

- one shared I2C address per chain;
- three-byte I2C control frames: opcode, target, value;
- target byte packs node ID in the high nibble and channel in the low nibble;
- one-hot arming ensures at most one target is selected at a time;
- SPI carries the selected target's data;
- a shared strobe can frame SPI chip-select activity.

The reference v3 implementation defines node IDs 1–15 and channels 0–15. It also defines identity reads and explicit reset/power/mode commands. Consult its normative specification before implementing a compatible selector.

## What must be added for fan control

Fan endpoints need a fan-specific SPI target protocol. At minimum it must define:

- protocol identity and firmware/capability version;
- fan-channel identity and output-stage capabilities;
- PWM period, duty, polarity, phase, and range limits;
- absolute-time scheduled updates and an atomic apply boundary;
- tachometer count/window and validity status;
- temperature/current/fault telemetry where the hardware actually measures them;
- command sequence/acknowledgement and CRC;
- local watchdog behavior that is independent of the hub.

A hub should be able to prepare the same future apply time on multiple endpoints, then allow each endpoint to apply locally at that time. Sending four immediate writes one after another is not phase-synchronous and must not be described as such.

## Synchronization extension

The fan endpoint clock must be aligned to the hub timebase. A possible I2SPI-specific mechanism is a dedicated synchronization pulse on a shared line while the chain is disarmed, with every fan endpoint capturing the same edge in hardware. This would be a fan-system extension, not a behavior supplied by I2SPI v3. Its electrical interaction with the reference CS_STROBE path must be checked, and it may require a separate sync conductor.

The firmware must measure/report synchronization uncertainty and drift. It must reject or defer a scheduled update when the endpoint's clock uncertainty exceeds the configured phase-error budget.

## Hardware boundary

The I2SPI reference uses an 8-conductor flat-cable topology and very specific electrical assumptions for low-current sensor chains. Do not reuse that connector/pinout for fan power or PWM wiring without a separate signal-integrity, current-return, protection, and thermal review. The reference ATtiny412 node is a chip-select gate/controller for sensors, not a drop-in fan PWM/tach controller.

## Emulator boundary

qemu_esp32 currently contains an I2SPI QEMU model and qtests for one-hot selection, identity, power state, software-CS fallback, bad frames, and SPI sensor transactions. That is a useful regression base for the selection plane. Its existing chain model targets ICM-45686 sensor behavior; fan-control SPI registers and output timing need a new model and qtests before the firmware can claim end-to-end fan I2SPI emulation.
