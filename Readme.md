## About

It is an offline TOTP system for a small office door unlock using esp32 as the main controller, DS3231 RTC - digital clock, ILI9341 TFT 2.8" touch display, 5v dc relay, EMI lock 24v.

## Hardware

- ESP32 NodeMCU, 30 pin (PlatformIO board `esp32doit-devkit-v1`)
- ILI9341 2.8" SPI display, 240x320, with XPT2046 resistive touch
- DS3231 RTC, 5V relay module, 24V EM lock (later steps)

## Wiring: display

The touch controller shares the SPI bus with the display, only the chip select is separate.

![Wiring, ESP32 30-pin to ILI9341 with XPT2046 touch](docs/wiring-display.svg)

The drawing is in [docs/wiring-display.svg](docs/wiring-display.svg), open it directly to zoom in.

| ESP32 pin | Display pin | Notes |
|-----------|-------------|-------|
| 3V3 | VCC | Logic is 3.3V, do not use 5V unless the module has a regulator set for it |
| 3V3 | LED | Backlight |
| GND | GND | Use both board GND pins if the module has two |
| GPIO18 (D18) | SCK and T_CLK | |
| GPIO23 (D23) | SDI (MOSI) and T_DIN | |
| GPIO19 (D19) | SDO (MISO) and T_DO | Needed for touch and the controller ID read |
| GPIO15 (D15) | CS | |
| GPIO2 (D2) | DC | |
| GPIO4 (D4) | RESET | |
| GPIO5 (D5) | T_CS | |
| not connected | T_IRQ | |

Display pins and driver options are set with `build_flags` in `platformio.ini`, the TFT_eSPI library reads them at compile time.

Kept free for the later steps: GPIO21/GPIO22 for the DS3231 (I2C), GPIO27 for the relay, and GPIO13/14/16/17/25/26/32/33 for a 4x4 keypad.

## Step 1: display bring-up

`src/main.cpp` is a test sketch. Build and upload it, then open the serial monitor at 115200.

- The screen shows a test card: title, colour bars, red/green/blue ramps, shapes.
- Touch anywhere: the spot is marked and the coordinates print on serial.
- Type `help` for commands: `test`, `paint`, `raw`, `cal`, `inv`, `rot`, `id`.

Before moving on, note down:

- Controller ID from serial (ILI9341 answers `93 41`).
- Whether colours look right or need `inv`. If so, `TFT_INVERSION_ON` goes into `build_flags`.
- Which rotation the door unit will use, and the calibration values printed by `cal`.
