## About

It is an offline TOTP system for a small office door unlock using a NodeMCU (ESP8266) as the main controller, DS3231 RTC - digital clock, ILI9341 TFT 2.8" touch display, 5v dc relay, EMI lock 24v.

## Hardware

- NodeMCU 0.9, ESP8266 on an ESP-12 module, 30 pins (PlatformIO board `nodemcu`). An ESP32 30-pin board is supported as an alternative, see below.
- ILI9341 2.8" SPI display, 240x320, with XPT2046 resistive touch
- DS3231 RTC, 5V relay module, 24V EM lock (later steps)

## Wiring: display

The touch controller shares the SPI bus with the display, only the chip select is separate.

![Wiring, NodeMCU 0.9 ESP8266 to ILI9341 with XPT2046 touch](docs/wiring-nodemcu-esp8266.svg)

The drawing is in [docs/wiring-nodemcu-esp8266.svg](docs/wiring-nodemcu-esp8266.svg), open it directly to zoom in.

| NodeMCU pin | Display pin | Notes |
|-------------|-------------|-------|
| 3.3V | VCC, LED, RESET | Logic is 3.3V, do not use 5V unless the module has a regulator set for it |
| GND | GND | |
| D5 (GPIO14) | SCK and T_CLK | The SPI pins are fixed to D5, D6 and D7 on the ESP8266 |
| D7 (GPIO13) | SDI (MOSI) and T_DIN | |
| D6 (GPIO12) | SDO (MISO) and T_DO | Needed for touch and the controller ID read |
| D4 (GPIO2) | CS | |
| D0 (GPIO16) | DC | |
| D3 (GPIO0) | T_CS | Also wired to the FLASH button on the board |
| not connected | T_IRQ | |

Go by the names printed on the display, the pin order differs between batches.

- Never connect `SDD3` to `SDCLK` on the left side of the board. They belong to the module's own flash chip.
- Do not press FLASH while the unit is running, it shares pin D3 with the touch chip select.
- D1 and D2 (I2C for the DS3231) and D8 (relay) are kept for the later steps. The board has no other free pins, so a separate 4x4 keypad would need an I2C expander.

Display pins and driver options are set with `build_flags` in `platformio.ini`, the TFT_eSPI library reads them at compile time.

## Alternative: ESP32 30-pin

The second environment `esp32doit-devkit-v1` in `platformio.ini` builds for a 30-pin ESP32 board. Pick it in the VS Code status bar before building or uploading. Wiring: [docs/wiring-esp32-30pin.svg](docs/wiring-esp32-30pin.svg).

| ESP32 pin | Display pin |
|-----------|-------------|
| 3V3 | VCC and LED |
| GND | GND |
| GPIO18 | SCK and T_CLK |
| GPIO23 | SDI (MOSI) and T_DIN |
| GPIO19 | SDO (MISO) and T_DO |
| GPIO15 | CS |
| GPIO2 | DC |
| GPIO4 | RESET |
| GPIO5 | T_CS |

## Step 1: display bring-up

`src/main.cpp` is a test sketch. The default environment is the NodeMCU: build and upload it, then open the serial monitor at 115200.

- The screen shows a test card: title, colour bars, red/green/blue ramps, shapes.
- Touch anywhere: the spot is marked and the coordinates print on serial.
- Type `help` for commands: `test`, `paint`, `raw`, `cal`, `inv`, `rot`, `id`.

Before moving on, note down:

- Controller ID from serial (ILI9341 answers `93 41`).
- Whether colours look right or need `inv`. If so, `TFT_INVERSION_ON` goes into `build_flags`.
- Which rotation the door unit will use, and the calibration values printed by `cal`.
