# Reference board profile: ESP32-S3 SuperMini

**Status:** reference target selected; exact physical board revision and GPIO wiring are not yet verified.

## Reference target

The first local hub is an ESP32-S3 SuperMini built with ESP-IDF 5.5.6 and the esp32s3 target. SuperMini is a third-party board format rather than one fixed Espressif reference design. The commonly documented ESP32-S3FH4R2 variant integrates 4 MB flash and 2 MB quad-SPI PSRAM, but visually similar boards can differ in memory, LED routing, charger circuitry and exposed pads.

Do not enable PWM or tach outputs merely because a pin appears in a generic pinout. Record the board vendor/batch, chip marking, flash/PSRAM package, front/back photographs and continuity-check results before freezing carrier wiring.

## GPIO constraints

- GPIO19/20 are used by the native USB interface; reserve them for USB.
- GPIO0 is associated with BOOT/strapping circuitry; do not use it for a signal that can alter boot mode.
- GPIO3, GPIO45 and GPIO46 are strapping-sensitive; avoid external pull states that can change reset-time sampling.
- GPIO48 is commonly routed to the onboard WS2812 RGB LED; reserve it unless that LED is explicitly removed or disabled.
- GPIO33–37 availability depends on the exact flash/PSRAM package. Octal memory configurations can consume these pins.
- GPIO39–42 may be needed for external JTAG; leave them available unless JTAG is intentionally traded away.
- GPIO43/44 are conventional UART0 pins on many variants; preserve them during initial bring-up if UART recovery/debug is needed.

A common FH4R2-style board guide lists GPIO1, GPIO2, GPIO4–8, GPIO15–18 and GPIO21 as general-purpose candidates. This is a candidate pool only, not a verified assignment for every SuperMini clone.

## Four-fan signal count

A four-fan hub needs at least nine independent low-voltage signals in this architecture:

| Signal | Count | Purpose |
|---|---:|---|
| PWM output | 4 | MCPWM generator output to an approved external fan-interface stage |
| Tach input | 4 | Rising-edge MCPWM capture from a conditioned tach signal |
| Shared PWM sync | 1 | GPIO-matrix sync source for MCPWM groups 0 and 1 |

The firmware requires four distinct PWM GPIOs, four distinct tach GPIOs and one distinct sync GPIO. It validates duplicates and collisions within this set. It cannot identify every board-specific conflict (USB, strapping, LED, memory, charger or JTAG), which remains a board-review responsibility.

## Electrical interface boundary

Do not connect a fan tach output directly to a SuperMini GPIO until its output topology and pull-up voltage are known. Some fan tach outputs are open-collector/open-drain and may be pulled up to a voltage unsuitable for the ESP32-S3. Use a reviewed 3.3 V-compatible conditioning/level-shifting circuit and an external pull-up where required.

The MCPWM pin is a logic output, not a fan power driver. The PWM electrical interface (open collector/open drain, inversion, pull-up voltage, frequency and safe idle state) must follow the exact fan specification and external transistor/buffer schematic. Fan motor current must never flow through the SuperMini.

The current backend rejects exact 0% and 100% duty. During configured activation delays it holds the characterized minimum-running duty; it does not electrically stop a fan. True electrical OFF and physical start staggering require a reviewed output-idle/polarity contract.

## Required board record before hardware enable

- Manufacturer, board revision/batch and exact ESP32-S3 package marking.
- Flash/PSRAM configuration and whether GPIO33–37 are reserved.
- Confirmed PWM/tach/sync GPIO table with continuity-tested header/pad identities.
- USB/JTAG/boot/LED/charger conflicts checked.
- PWM output-buffer schematic, tach level-shifter schematic and common-ground design.
- Fan part numbers, tach pulses/revolution, PWM electrical specification, startup duty and safe fallback duty.
- Scope/logic-analyzer measurements for reset, boot, controller enable, tach capture and power-loss behavior.

External references: [Espressif ESP32-S3 hardware design checklist](https://documentation.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/schematic-checklist.html), [common SuperMini pinout notes](https://qualityrcparts.com/esp32-s3-supermini-pinout/), and [Generic ESP32-S3 SuperMini board notes](https://circuitpython.org/board/generic_esp32s3_supermini/).
