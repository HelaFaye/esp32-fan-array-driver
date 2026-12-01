# Reference board profile: ESP32-S3 SuperMini (four-port V1)

**Status:** selected as the current controller/dev-board target. The exact SuperMini manufacturer, board revision and pin continuity are not yet confirmed. The GPIO map below is the proposed V1 map from the handoff, not a universal SuperMini pinout.

## 1. Target and firmware baseline

- MCU: ESP32-S3, two Xtensa LX7 cores.
- Development/control board: ESP32-S3 SuperMini.
- SDK: ESP-IDF 5.5.6.
- Build target: `esp32s3`.
- Initial V1: four fan ports.
- Core 0 handles USB host protocol and sensor/curve housekeeping. The fan-hub SPI-slave protocol and I2SPI command leases are optional remote-module features; optional ESP-NOW must not compete as a second command authority.
- Core 1 owns LEDC/Pcnt/tach timestamp and the 1 kHz local control task.

SuperMini is a third-party board format, not one fixed Espressif reference design. Confirm the chip/package marking, flash/PSRAM type, LED routing, regulator/USB wiring and exposed pads from the exact board batch before assigning the carrier PCB.

## 2. Proposed four-port V1 signal map

| Function | Fan 0 | Fan 1 | Fan 2 | Fan 3 |
|---|---:|---:|---:|---:|
| LEDC PWM output | GPIO4 | GPIO5 | GPIO6 | GPIO7 |
| PCNT / GPIO tach input | GPIO8 | GPIO9 | GPIO10 | GPIO11 |
| LEDC resource | Timer 0 / channel 0 | Timer 1 / channel 1 | Timer 2 / channel 2 | Timer 3 / channel 3 |
| PCNT resource | Unit 0 | Unit 1 | Unit 2 | Unit 3 |

Other handoff-proposed resources:
- GPIO19/20: native USB D-/D+; reserve for USB-C data.
- GPIO0: BOOT button / strapping pin; may be considered for a runtime pairing button only after the boot circuit and input behavior are reviewed.
- GPIO1/2: proposed TMP102 SDA/SCL with appropriate I2C pull-ups.
- GPIO12: proposed external NTC ADC input.
- GPIO13: proposed USB-C PD voltage sense through a suitably sized divider.
- GPIO48 (or a verified alternative): addressable status LED; many boards route GPIO48 to an onboard RGB LED.
- Optional only, if a remote SPI-controller module uses I2SPI: one additional S3 GPIO output for a local `SPI_READY` trace to that module's ATtiny412 selector PA3 input. This is not needed for the direct-wired four-port fan hub and is not an I2SPI cable conductor.

The firmware Kconfig defaults use PWM GPIO4–7 and tach GPIO8–11. Runtime checks reject duplicate assignments and several known reserved GPIOs, but software cannot identify every clone-specific routing conflict.

## 3. GPIO exclusions and board-dependent pins

- GPIO0, GPIO3, GPIO45 and GPIO46 are strapping-sensitive; do not attach an external circuit that changes reset-time sampling.
- GPIO19/20 are native USB and are reserved.
- GPIO48 is often routed to the onboard RGB LED.
- GPIO33–37 may be consumed by flash/PSRAM, depending on the exact module/package.
- GPIO39–42 are left free for possible external JTAG.
- GPIO43/44 are left free for UART0 recovery/debug during initial bring-up.
- Confirm any SuperMini onboard LED, charging/USB circuitry and regulator connections before making the carrier.

GPIO4–11 are proposed by the original V1 plan as candidate fan signals; that mapping still requires continuity and board-revision verification.

## 4. Four-pin fan connector electrical interface

The V1 carrier connects standard four-pin fan headers:
1. Ground.
2. +12 V fan rail.
3. Tach open-collector output.
4. PWM control input.

Proposed signal conditioning from the handoff:
- Tach: 10 kΩ pull-up to 3.3 V, 100 Ω series resistor and 1 nF capacitor to ground near the MCU input.
- PWM: non-inverting open-drain buffer (for example SN74LVC07A) between the LEDC signal and fan Pin 4. Verify exact buffer supply, output topology and polarity.
- The MCU GPIO must never be exposed to a fan tach pull-up at 5 V or 12 V.
- Fan motor current must never flow through the SuperMini GPIO, regulator or USB data ground trace.

PCNT counts tach falling edges with a 1,000 ns default glitch filter. The GPIO negative-edge ISR timestamps each event using the ESP-IDF microsecond timer. Two tach pulses per mechanical revolution is the V1 default profile assumption; verify the selected fan's pulses/revolution.

## 5. Fan power and USB-C PD

The original four-port V1 proposal uses a USB-C PD sink requesting a 12 V rail (CH224K or STUSB4500 class), a power-good-controlled fan-rail switch, per-port PTC protection, bulk/local decoupling and a separate 3.3 V buck regulator for the S3 logic.

The handoff lists 12 V at up to 3 A (36 W) as the V1 USB-C PD target. That is not automatically sufficient for every fan set: compute continuous and startup current from the actual four fan datasheets and measure inrush. Use an external 12 V source or a higher-capacity power design if the aggregate load exceeds the negotiated contract, connector, copper, PTC or thermal limits.

USB-C VBUS fallback at 5 V may support MCU programming/configuration, but do not connect the 5 V fallback rail directly to a 12 V fan input. The power-good and fan-rail gating must ensure no incorrect-voltage fan operation during PD negotiation or detach.

## 6. Required board record before hardware enable

- Manufacturer, board revision/batch and ESP32-S3 package marking.
- Flash/PSRAM configuration and GPIO33–37 availability.
- Continuity-checked PWM4–7 and tach8–11 pad/header mapping.
- Confirmed native USB19/20, button/strap0, I2C1/2, LED48, UART/JTAG conflicts.
- Only if optional remote SPI-module expansion is selected: continuity-verified `SPI_READY` output, selector-side PA3 input, removal of the generic sensor-power FET connection, common 3.3 V logic reference, hardware default-low pull-down, and reset/power-sequencing behavior.
- Complete fan PWM open-drain buffer schematic and verified polarity.
- Tach pull-up/RC schematic and confirmation that input levels remain 0–3.3 V.
- 12 V power tree, PD contract, power-good gating, port protection, ground return, connector/current and startup margin.
- Actual fan part numbers, tach PPR, startup/minimum RPM, PWM frequency, pull-up/electrical spec and safe fallback.
- Oscilloscope/logic-analyzer proof of 25 kHz PWM, duty, tach edge timing, power sequencing, and behavior during reset/detach.

## References

- [Espressif ESP32-S3 hardware design checklist](https://documentation.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/schematic-checklist.html)
- [Common ESP32-S3 SuperMini pinout notes](https://qualityrcparts.com/esp32-s3-supermini-pinout/)
- [Generic ESP32-S3 SuperMini board notes](https://circuitpython.org/board/generic_esp32s3_supermini/)
