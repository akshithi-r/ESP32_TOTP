// Door TOTP project, step 1: confirm the board drives the ILI9341 panel and the
// XPT2046 touch controller answers. The board, pins and panel options come from
// platformio.ini, TFT_eSPI reads the build_flags at compile time.
//
// Serial monitor (115200), one word per line:
//   test   draw the test card
//   paint  blank screen, draw with a fingertip
//   raw    print raw touch readings while the screen is pressed
//   cal    calibrate touch, tap the tip of the four corner arrows
//   inv    toggle colour inversion
//   rot    turn the picture 90 degrees
//   id     read the controller ID again
//   help   list the above

#include <EEPROM.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#ifdef ESP8266
#include <ESP8266WiFi.h>
#endif

static TFT_eSPI tft;

#ifdef ESP8266
static const char CHIP_NAME[] = "ESP8266";
#else
static const char CHIP_NAME[] = "ESP32";
#endif

// Settings that survive a power cycle, kept as one EEPROM record.
struct Settings {
  uint8_t magic;
  uint8_t rotation;
  uint8_t inverted;
  uint8_t calRotation;
  uint16_t cal[5];
};
static const uint8_t SETTINGS_MAGIC = 0xA5;

// Rough mapping used until a calibration has been made for the current rotation.
static uint16_t fallbackCal[5] = {300, 3900, 300, 3900, 3};

enum class Screen : uint8_t { Test, Paint, Raw };
static Screen screen = Screen::Test;
static uint8_t rotation = 0;
static bool inverted = false;
static uint16_t calData[5];
static uint8_t calRotation = 255;

static const uint16_t PENS[6] = {TFT_WHITE, TFT_RED, TFT_YELLOW, TFT_GREEN, TFT_CYAN, TFT_MAGENTA};
static uint8_t pen = 0;
static bool wasTouched = false;
static uint32_t lastTouchPrint = 0;

static void loadSettings() {
  Settings saved;
  EEPROM.begin(sizeof(Settings));
  EEPROM.get(0, saved);
  if (saved.magic != SETTINGS_MAGIC) {
    return;
  }
  rotation = saved.rotation < 4 ? saved.rotation : 0;
  inverted = saved.inverted != 0;
  memcpy(calData, saved.cal, sizeof(calData));
  calRotation = saved.calRotation;
}

static void saveSettings() {
  Settings saved;
  saved.magic = SETTINGS_MAGIC;
  saved.rotation = rotation;
  saved.inverted = inverted ? 1 : 0;
  saved.calRotation = calRotation;
  memcpy(saved.cal, calData, sizeof(saved.cal));
  EEPROM.put(0, saved);
  EEPROM.commit();
}

// Centred text. font 2 and 4 are the built-in bitmaps, font 1 is whichever free
// font was last selected with setFreeFont().
static void centreText(const char *text, int32_t y, uint8_t font, uint16_t color) {
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(color);
  tft.drawString(text, tft.width() / 2, y, font);
}

static void printId() {
  // 0x04 is RDDID. An ILI9341 answers 93 41; all 00 or all FF usually means
  // the MISO wire is missing, so touch will not work either.
  uint8_t id[4];
  for (uint8_t i = 0; i < 4; ++i) {
    id[i] = tft.readcommand8(0x04, i);
  }
  Serial.printf("Controller ID %02X %02X %02X %02X (ILI9341 reads 93 41 xx xx)\n", id[0], id[1], id[2], id[3]);
  if (id[0] != 0x93) {
    Serial.println("Unexpected ID, check the SDO (MISO) wire");
  }
}

static void drawTestCard() {
  const int32_t w = tft.width();
  const int32_t h = tft.height();
  tft.fillScreen(TFT_BLACK);

  const int32_t title = h / 14;
  tft.setFreeFont(&FreeSansBold12pt7b);
  char line[40];
  snprintf(line, sizeof(line), "%s + ILI9341", CHIP_NAME);
  centreText(line, title, 1, TFT_WHITE);
  snprintf(line, sizeof(line), "TFT_eSPI %s", TFT_ESPI_VERSION);
  centreText(line, title + 22, 2, TFT_LIGHTGREY);
  snprintf(line, sizeof(line), "%ldx%ld rot %u %s", (long)w, (long)h, rotation, inverted ? "inv" : "");
  centreText(line, title + 38, 1, TFT_LIGHTGREY);

  // Solid bars, each must be exactly its own colour.
  static const uint16_t bars[8] = {
      TFT_WHITE, TFT_RED, TFT_YELLOW, TFT_GREEN, TFT_CYAN, TFT_BLUE, TFT_MAGENTA, TFT_DARKGREY,
  };
  const int32_t barTop = title + 48;
  const int32_t barW = w / 8;
  for (uint8_t i = 0; i < 8; ++i) {
    tft.fillRect(i * barW, barTop, barW, 20, bars[i]);
  }

  // Dark to bright ramps, red then green then blue.
  for (int32_t x = 0; x < w; ++x) {
    uint8_t v = (uint8_t)(x * 255 / (w - 1));
    tft.drawFastVLine(x, barTop + 24, 8, tft.color565(v, 0, 0));
    tft.drawFastVLine(x, barTop + 34, 8, tft.color565(0, v, 0));
    tft.drawFastVLine(x, barTop + 44, 8, tft.color565(0, 0, v));
    if ((x & 15) == 0) {
      yield();
    }
  }

  // Shapes, one per quarter of the width.
  const int32_t top = barTop + 62;
  const int32_t bottom = h - 36;
  const int32_t mid = (top + bottom) / 2;
  const int32_t qw = w / 4;
  tft.fillRoundRect(8, top + 8, qw - 16, bottom - top - 16, 8, TFT_DARKGREEN);
  tft.drawRoundRect(8, top + 8, qw - 16, bottom - top - 16, 8, TFT_WHITE);
  tft.fillCircle(qw * 1.5f, mid, (bottom - top) / 2 - 12, TFT_DARKCYAN);
  tft.drawCircle(qw * 1.5f, mid, (bottom - top) / 2 - 12, TFT_YELLOW);
  tft.drawTriangle(qw * 2 + 12, bottom - 12, qw * 3 - 12, bottom - 12, qw * 2.5f, top + 12, TFT_MAGENTA);
  for (int32_t y = top + 8; y < bottom - 8; y += 4) {
    for (int32_t x = qw * 3 + 12; x < w - 12; x += 4) {
      if (((x + y) / 4) % 2 == 0) {
        tft.fillRect(x, y, 4, 4, TFT_ORANGE);
      }
    }
  }

  centreText("Touch the screen", h - 12, 2, TFT_GREEN);
  Serial.printf("Test card drawn, %ldx%ld\n", (long)w, (long)h);
}

static void drawPaint() {
  tft.fillScreen(TFT_BLACK);
  tft.fillRect(0, 0, tft.width(), 20, TFT_NAVY);
  centreText("Paint: type help", 10, 2, TFT_WHITE);
}

static void redraw() {
  if (screen == Screen::Test) {
    drawTestCard();
  } else if (screen == Screen::Paint) {
    drawPaint();
  } else {
    tft.fillScreen(TFT_DARKGREY);
    centreText("Raw touch readings on serial", tft.height() / 2, 2, TFT_WHITE);
  }
}

// The touch axes only match the picture in the rotation the calibration was made in.
static void applyRotation() {
  tft.setRotation(rotation);
  tft.setTouch(calRotation == rotation ? calData : fallbackCal);
}

static void runCal() {
  Serial.println("Tap the tip of each arrow as it appears, press RST to abort");
  tft.fillScreen(TFT_BLACK);
  tft.calibrateTouch(calData, TFT_WHITE, TFT_BLACK, 15);
  calRotation = rotation;
  saveSettings();
  tft.setTouch(calData);
  Serial.printf("Calibration %u %u %u %u %u saved for rotation %u\n", calData[0], calData[1], calData[2], calData[3],
                calData[4], calRotation);
  screen = Screen::Paint;
  drawPaint();
}

static void showTouch() {
  uint16_t x, y;
  bool touched = tft.getTouch(&x, &y);
  if (touched && !wasTouched) {
    pen = (pen + 1) % 6;
    lastTouchPrint = 0;
  }
  wasTouched = touched;
  if (!touched) {
    return;
  }
  if (millis() - lastTouchPrint >= 500) {
    uint16_t rawX, rawY;
    tft.getTouchRaw(&rawX, &rawY);
    Serial.printf("Touch %u,%u  raw %u,%u  z %u\n", x, y, rawX, rawY, tft.getTouchRawZ());
    lastTouchPrint = millis();
  }
  if (screen == Screen::Paint) {
    tft.fillCircle(x, y, 3, PENS[pen]);
    return;
  }
  // On the test card just mark the spot, the picture stays readable.
  tft.drawCircle(x, y, 10, TFT_WHITE);
  tft.drawLine(x - 14, y, x + 14, y, TFT_WHITE);
  tft.drawLine(x, y - 14, x, y + 14, TFT_WHITE);
}

static void serviceRaw() {
  uint16_t z = tft.getTouchRawZ();
  if (z > 350) {
    uint16_t rawX, rawY;
    tft.getTouchRaw(&rawX, &rawY);
    Serial.printf("Raw x %u y %u z %u\n", rawX, rawY, z);
  }
  delay(50);
}

static void handleLine(char *line) {
  while (*line == ' ') {
    ++line;
  }
  for (char *p = line; *p; ++p) {
    *p = toupper(*p);
  }

  if (strcmp(line, "TEST") == 0) {
    screen = Screen::Test;
  } else if (strcmp(line, "PAINT") == 0) {
    screen = Screen::Paint;
  } else if (strcmp(line, "RAW") == 0) {
    screen = Screen::Raw;
    Serial.println("Raw readings print while the screen is pressed, type paint to leave");
  } else if (strcmp(line, "CAL") == 0) {
    runCal();
    return;
  } else if (strcmp(line, "INV") == 0) {
    inverted = !inverted;
    saveSettings();
    tft.invertDisplay(inverted);
    Serial.printf("Inversion %s\n", inverted ? "on" : "off");
  } else if (strcmp(line, "ROT") == 0) {
    rotation = (rotation + 1) % 4;
    saveSettings();
    applyRotation();
    if (calRotation != rotation) {
      Serial.println("Touch is not calibrated for this rotation, type cal");
    }
    Serial.printf("Rotation %u\n", rotation);
  } else if (strcmp(line, "ID") == 0) {
    printId();
    return;
  } else if (strcmp(line, "HELP") == 0 || strcmp(line, "?") == 0) {
    Serial.println("test paint raw cal inv rot id");
    return;
  } else {
    Serial.println("Type help");
    return;
  }
  redraw();
}

static void serviceSerial() {
  static char lineBuf[32];
  static uint8_t lineLen = 0;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') {
      continue;
    }
    if (c == '\n') {
      lineBuf[lineLen] = '\0';
      handleLine(lineBuf);
      lineLen = 0;
      continue;
    }
    if (lineLen < sizeof(lineBuf) - 1) {
      lineBuf[lineLen++] = c;
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\nILI9341 bring-up test");
#ifdef ESP8266
  // Offline unit, keep the radio off.
  WiFi.mode(WIFI_OFF);
  WiFi.forceSleepBegin();
#endif
  Serial.printf("Pins CS %d DC %d RST %d, touch CS %d, SPI %d/%d/%d\n", TFT_CS, TFT_DC, TFT_RST, TOUCH_CS, TFT_SCLK,
                TFT_MOSI, TFT_MISO);

  loadSettings();

  tft.init();
  applyRotation();
  tft.invertDisplay(inverted);
  printId();
  Serial.printf("Panel %ux%u, rotation %u, inversion %s\n", tft.width(), tft.height(), rotation,
                inverted ? "on" : "off");
  Serial.println("Type help for commands");

  drawTestCard();
}

void loop() {
  serviceSerial();
  if (screen == Screen::Raw) {
    serviceRaw();
    return;
  }
  showTouch();
}
