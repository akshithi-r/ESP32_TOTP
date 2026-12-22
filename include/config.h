#pragma once

#include <Arduino.h>

// Offline door TOTP on a NodeMCU (ESP8266). The ILI9341 touch panel is the keypad.
//
// D1 GPIO5  SCL  -> DS3231 SCL
// D2 GPIO4  SDA  -> DS3231 SDA
// D5 GPIO14 SCK  -> TFT SCK and T_CLK
// D7 GPIO13 MOSI -> TFT SDI/MOSI and T_DIN
// D6 GPIO12 MISO -> TFT SDO/MISO and T_DO
// D3 GPIO0       -> TFT CS          (idle high; also the FLASH button)
// D4 GPIO2       -> TFT DC
// D0 GPIO16      -> T_CS
// D8 GPIO15      -> 1k to NPN base  (HIGH runs the unlock pulse)
// TFT RESET -> 3V3, TFT LED -> 3V3
// TFT VCC and DS3231 VCC -> 3V3 (not 5V)
// Relay module VCC -> 5V, GND -> GND, IN -> NPN collector
// Lock +24V feeds the relay COM/NC contact. Coil off = locked.

static const uint8_t PIN_SDA = D2;
static const uint8_t PIN_SCL = D1;
static const uint8_t PIN_TFT_CS = D3;
static const uint8_t PIN_TFT_DC = D4;
static const uint8_t PIN_TOUCH_CS = D0;
static const uint8_t PIN_RELAY = D8;
static const int8_t PIN_TFT_RST = -1;

static const uint32_t TFT_SPI_HZ = 16000000;
static const uint8_t TFT_ROTATION = 0;
static const int16_t SCREEN_W = 240;
static const int16_t SCREEN_H = 320;

static const uint8_t RELAY_UNLOCK = HIGH;
static const uint8_t RELAY_LOCKED = LOW;

static const uint32_t UNLOCK_MS = 5000;
static const uint32_t DENIED_MS = 2000;
static const uint8_t MAX_FAILS = 5;
static const uint32_t LOCKOUT_MS = 60000;
static const uint8_t TOTP_WINDOW = 1;
static const uint32_t TOTP_STEP = 30;

// Added to the RTC for the clock on screen. Codes are checked in UTC.
static const int32_t TZ_OFFSET_SEC = 19800;

static const uint8_t MAX_USERS = 8;
static const uint8_t NAME_LEN = 16;
static const uint8_t KEY_MAX = 32;

struct TouchCal {
  int16_t minX;
  int16_t maxX;
  int16_t minY;
  int16_t maxY;
  uint8_t swapXY;
  uint8_t valid;
};

struct User {
  uint8_t used;
  char name[NAME_LEN];
  uint8_t keyLen;
  uint8_t key[KEY_MAX];
};
