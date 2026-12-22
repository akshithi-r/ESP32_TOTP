#include <ESP8266WiFi.h>
#include <SPI.h>
#include <Wire.h>

#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <RTClib.h>
#include <XPT2046_Touchscreen.h>

#include "config.h"
#include "storage.h"
#include "totp.h"

Adafruit_ILI9341 tft(PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
XPT2046_Touchscreen touch(PIN_TOUCH_CS);
RTC_DS3231 rtc;

enum class Mode : uint8_t { Calibrate, Ready, Result, Lockout };
enum class Field : uint8_t { UserId, Code };

struct Key {
  int16_t x;
  int16_t y;
  int16_t w;
  int16_t h;
  char glyph;
};

static Key keys[12];
static TouchCal cal;
static bool rtcOk = false;

static Mode mode = Mode::Ready;
static Field field = Field::UserId;
static char entry[8];
static uint8_t entryLen = 0;
static uint8_t fails = 0;
static uint8_t selectedSlot = 0;
static char selectedName[NAME_LEN];
static char statusText[28];
static bool statusOk = false;

static uint32_t unlockUntil = 0;
static bool relayOn = false;
static uint32_t resultUntil = 0;
static uint32_t lockoutUntil = 0;
static uint32_t lastTick = 0;
static uint32_t lastTap = 0;
static uint8_t calStep = 0;
static int calX[4];
static int calY[4];

static const int16_t KEY_TOP = 108;
static const int16_t KEY_W = 70;
static const int16_t KEY_H = 46;
static const int16_t KEY_GAP = 6;

static bool deadlineReached(uint32_t deadline) {
  return (int32_t)(millis() - deadline) >= 0;
}

static void restoreSpi() {
  digitalWrite(PIN_TFT_CS, HIGH);
  digitalWrite(PIN_TOUCH_CS, HIGH);
  SPI.beginTransaction(SPISettings(TFT_SPI_HZ, MSBFIRST, SPI_MODE0));
  SPI.endTransaction();
}

static void setRelay(bool unlock) {
  digitalWrite(PIN_RELAY, unlock ? RELAY_UNLOCK : RELAY_LOCKED);
  relayOn = unlock;
}

static void serviceRelay() {
  if (relayOn && deadlineReached(unlockUntil)) {
    setRelay(false);
  }
}

static void clearEntry() {
  entryLen = 0;
  entry[0] = '\0';
  field = Field::UserId;
  selectedSlot = 0;
  selectedName[0] = '\0';
}

static void layoutKeys() {
  static const char labels[] = "123456789C0K";
  for (int i = 0; i < 12; ++i) {
    int col = i % 3;
    int row = i / 3;
    keys[i].x = 8 + col * (KEY_W + KEY_GAP);
    keys[i].y = KEY_TOP + row * (KEY_H + KEY_GAP);
    keys[i].w = KEY_W;
    keys[i].h = KEY_H;
    keys[i].glyph = labels[i];
  }
}

static void drawCentered(const char *text, int16_t y, uint8_t size, uint16_t color) {
  tft.setTextSize(size);
  tft.setTextColor(color);
  int16_t x1, y1;
  uint16_t w, h;
  tft.getTextBounds(text, 0, y, &x1, &y1, &w, &h);
  int16_t x = (SCREEN_W - (int16_t)w) / 2;
  if (x < 0) {
    x = 0;
  }
  tft.setCursor(x, y);
  tft.print(text);
}

static uint16_t keyColor(char glyph) {
  if (glyph == 'K') {
    return 0x0320;
  }
  if (glyph == 'C') {
    return 0x6000;
  }
  return 0x18C3;
}

static void drawKey(const Key &key) {
  uint16_t color = keyColor(key.glyph);
  tft.fillRoundRect(key.x, key.y, key.w, key.h, 6, color);
  tft.drawRoundRect(key.x, key.y, key.w, key.h, 6, ILI9341_WHITE);
  char label[4] = {key.glyph == 'K' ? 'O' : key.glyph, '\0', '\0', '\0'};
  if (key.glyph == 'K') {
    strcpy(label, "OK");
  }
  tft.setTextSize(2);
  tft.setTextColor(ILI9341_WHITE);
  int16_t x1, y1;
  uint16_t w, h;
  tft.getTextBounds(label, 0, 0, &x1, &y1, &w, &h);
  tft.setCursor(key.x + (key.w - (int16_t)w) / 2, key.y + (key.h - (int16_t)h) / 2);
  tft.print(label);
}

static void drawClock() {
  tft.fillRect(0, 0, SCREEN_W, 58, ILI9341_BLACK);
  if (!rtcOk) {
    drawCentered("No clock", 8, 2, ILI9341_RED);
    drawCentered("Check DS3231", 32, 2, ILI9341_WHITE);
    return;
  }

  DateTime utc = rtc.now();
  DateTime local(utc.unixtime() + TZ_OFFSET_SEC);
  char line[28];
  snprintf(line, sizeof(line), "%02d:%02d:%02d", local.hour(), local.minute(), local.second());
  drawCentered(line, 6, 3, ILI9341_WHITE);

  if (rtc.lostPower()) {
    drawCentered("Set clock via USB", 36, 2, ILI9341_RED);
    return;
  }
  uint32_t left = TOTP_STEP - (utc.unixtime() % TOTP_STEP);
  snprintf(line, sizeof(line), "%02d/%02d  %lus", local.day(), local.month(), (unsigned long)left);
  drawCentered(line, 36, 2, 0x7BEF);
}

static void drawEntry() {
  tft.fillRect(0, 58, SCREEN_W, KEY_TOP - 62, ILI9341_BLACK);
  if (field == Field::UserId) {
    drawCentered("User number", 62, 2, 0x7BEF);
  } else {
    drawCentered(selectedName, 62, 2, ILI9341_CYAN);
  }

  char shown[12];
  if (entryLen == 0) {
    strcpy(shown, field == Field::UserId ? "__" : "______");
  } else {
    strncpy(shown, entry, sizeof(shown) - 1);
    shown[sizeof(shown) - 1] = '\0';
  }
  drawCentered(shown, 84, 2, ILI9341_WHITE);
}

static void drawHeader() {
  drawClock();
  drawEntry();
}

static void drawKeypad() {
  for (int i = 0; i < 12; ++i) {
    drawKey(keys[i]);
  }
}

static void drawReady() {
  tft.fillScreen(ILI9341_BLACK);
  drawHeader();
  drawKeypad();
}

static void drawResult() {
  tft.fillScreen(statusOk ? 0x0200 : 0x4000);
  drawCentered(statusOk ? "Unlocked" : "Denied", 110, 3, ILI9341_WHITE);
  if (statusText[0] != '\0') {
    drawCentered(statusText, 150, 2, ILI9341_WHITE);
  }
}

static void drawLockout() {
  uint32_t left = deadlineReached(lockoutUntil) ? 0 : (lockoutUntil - millis()) / 1000;
  tft.fillScreen(ILI9341_BLACK);
  drawCentered("Wait", 110, 3, ILI9341_RED);
  char line[16];
  snprintf(line, sizeof(line), "%lus", (unsigned long)left);
  drawCentered(line, 150, 3, ILI9341_WHITE);
}

static void drawCal() {
  tft.fillScreen(ILI9341_BLACK);
  drawCentered("Tap the dot", 130, 2, ILI9341_WHITE);
  char line[8];
  snprintf(line, sizeof(line), "%u / 4", calStep + 1);
  drawCentered(line, 160, 2, 0x7BEF);
  static const int16_t pts[4][2] = {
      {24, 24},
      {SCREEN_W - 24, 24},
      {SCREEN_W - 24, SCREEN_H - 24},
      {24, SCREEN_H - 24},
  };
  tft.fillCircle(pts[calStep][0], pts[calStep][1], 10, ILI9341_YELLOW);
  tft.drawCircle(pts[calStep][0], pts[calStep][1], 14, ILI9341_WHITE);
}

static void showResult(bool ok, const char *text) {
  statusOk = ok;
  strncpy(statusText, text, sizeof(statusText) - 1);
  statusText[sizeof(statusText) - 1] = '\0';
  mode = Mode::Result;
  resultUntil = millis() + (ok ? UNLOCK_MS : DENIED_MS);
  drawResult();
}

static void noteFailure(const char *text) {
  if (fails < 255) {
    ++fails;
  }
  showResult(false, text);
}

static void submitCode() {
  if (!rtcOk || rtc.lostPower()) {
    noteFailure("Clock not set");
    return;
  }
  User user;
  if (!userLoad(selectedSlot, user)) {
    noteFailure("Unknown user");
    return;
  }
  int code = atoi(entry);
  if (totpMatches(user.key, user.keyLen, rtc.now().unixtime(), code, TOTP_WINDOW)) {
    fails = 0;
    unlockUntil = millis() + UNLOCK_MS;
    setRelay(true);
    showResult(true, user.name);
    return;
  }
  noteFailure("Wrong code");
}

static void acceptUser() {
  if (entryLen == 0) {
    return;
  }
  int slot = atoi(entry);
  User user;
  if (slot < 1 || slot > MAX_USERS || !userLoad((uint8_t)slot, user)) {
    noteFailure("Unknown user");
    return;
  }
  selectedSlot = (uint8_t)slot;
  strncpy(selectedName, user.name, NAME_LEN);
  selectedName[NAME_LEN - 1] = '\0';
  field = Field::Code;
  entryLen = 0;
  entry[0] = '\0';
  drawEntry();
}

static void onGlyph(char glyph) {
  if (glyph >= '0' && glyph <= '9') {
    uint8_t limit = field == Field::UserId ? 2 : 6;
    if (entryLen >= limit) {
      return;
    }
    entry[entryLen++] = glyph;
    entry[entryLen] = '\0';
    drawEntry();
    if (field == Field::Code && entryLen == 6) {
      submitCode();
    }
    return;
  }
  if (glyph == 'C') {
    if (entryLen > 0) {
      entry[--entryLen] = '\0';
      drawEntry();
      return;
    }
    if (field == Field::Code) {
      field = Field::UserId;
      selectedSlot = 0;
      selectedName[0] = '\0';
      drawEntry();
    }
    return;
  }
  if (glyph == 'K') {
    if (field == Field::UserId) {
      acceptUser();
    } else if (entryLen == 6) {
      submitCode();
    }
  }
}

static bool mapTouch(int rawX, int rawY, int &sx, int &sy) {
  int ax = cal.swapXY ? rawY : rawX;
  int ay = cal.swapXY ? rawX : rawY;
  if (cal.minX == cal.maxX || cal.minY == cal.maxY) {
    return false;
  }
  long mx = map(ax, cal.minX, cal.maxX, 0, SCREEN_W);
  long my = map(ay, cal.minY, cal.maxY, 0, SCREEN_H);
  if (mx < -20 || my < -20 || mx > SCREEN_W + 20 || my > SCREEN_H + 20) {
    return false;
  }
  if (mx < 0) {
    mx = 0;
  }
  if (my < 0) {
    my = 0;
  }
  if (mx >= SCREEN_W) {
    mx = SCREEN_W - 1;
  }
  if (my >= SCREEN_H) {
    my = SCREEN_H - 1;
  }
  sx = (int)mx;
  sy = (int)my;
  return true;
}

static bool sampleRaw(int &x, int &y) {
  if (!touch.touched()) {
    return false;
  }
  delay(15);
  long sx = 0;
  long sy = 0;
  int n = 0;
  for (int i = 0; i < 6; ++i) {
    if (!touch.touched()) {
      break;
    }
    TS_Point p = touch.getPoint();
    sx += p.x;
    sy += p.y;
    ++n;
    delay(5);
  }
  uint32_t start = millis();
  while (touch.touched() && (int32_t)(millis() - start) < 800) {
    delay(10);
    yield();
  }
  restoreSpi();
  if (n < 2) {
    return false;
  }
  x = (int)(sx / n);
  y = (int)(sy / n);
  return true;
}

static void startCal();

static void finishCal() {
  int dx = abs(calX[1] - calX[0]);
  int dy = abs(calY[1] - calY[0]);
  TouchCal next;
  memset(&next, 0, sizeof(next));
  next.swapXY = dy > dx ? 1 : 0;
  int ax[4];
  int ay[4];
  for (int i = 0; i < 4; ++i) {
    ax[i] = next.swapXY ? calY[i] : calX[i];
    ay[i] = next.swapXY ? calX[i] : calY[i];
  }
  next.minX = (ax[0] + ax[3]) / 2;
  next.maxX = (ax[1] + ax[2]) / 2;
  next.minY = (ay[0] + ay[1]) / 2;
  next.maxY = (ay[2] + ay[3]) / 2;
  if (next.minX == next.maxX || next.minY == next.maxY) {
    Serial.println("ERR calibration had no range, starting again");
    startCal();
    return;
  }
  int padX = (next.maxX - next.minX) / 12;
  int padY = (next.maxY - next.minY) / 12;
  next.minX -= padX;
  next.maxX += padX;
  next.minY -= padY;
  next.maxY += padY;
  next.valid = 0xC5;
  cal = next;
  calSave(cal);
  Serial.printf("Touch cal x %d..%d y %d..%d swap %u\n", cal.minX, cal.maxX, cal.minY, cal.maxY, cal.swapXY);
  mode = Mode::Ready;
  clearEntry();
  drawReady();
}

static void serviceCal() {
  int x, y;
  if (!sampleRaw(x, y)) {
    return;
  }
  calX[calStep] = x;
  calY[calStep] = y;
  Serial.printf("Cal %u raw %d %d\n", calStep + 1, x, y);
  ++calStep;
  if (calStep >= 4) {
    finishCal();
    return;
  }
  drawCal();
}

static void serviceTouch() {
  if (millis() - lastTap < 250) {
    return;
  }
  int rawX, rawY;
  if (!sampleRaw(rawX, rawY)) {
    return;
  }
  lastTap = millis();
  int x, y;
  if (!mapTouch(rawX, rawY, x, y)) {
    return;
  }
  Serial.printf("Touch %d %d\n", x, y);
  for (int i = 0; i < 12; ++i) {
    const Key &key = keys[i];
    if (x >= key.x && x < key.x + key.w && y >= key.y && y < key.y + key.h) {
      onGlyph(key.glyph);
      return;
    }
  }
}

static void startCal() {
  calStep = 0;
  mode = Mode::Calibrate;
  drawCal();
  Serial.println("Tap the four dots, top-left then top-right, bottom-right, bottom-left");
}

static char lineBuf[140];
static uint8_t lineLen = 0;

static char *nextToken(char *&cursor) {
  while (*cursor == ' ') {
    ++cursor;
  }
  if (*cursor == '\0') {
    return nullptr;
  }
  char *start = cursor;
  while (*cursor && *cursor != ' ') {
    ++cursor;
  }
  if (*cursor) {
    *cursor = '\0';
    ++cursor;
  }
  return start;
}

static void handleLine(char *line) {
  while (*line == ' ') {
    ++line;
  }
  if (*line == '\0') {
    return;
  }
  char *cursor = line;
  char *cmd = nextToken(cursor);
  if (cmd == nullptr) {
    return;
  }
  for (char *p = cmd; *p; ++p) {
    *p = toupper(*p);
  }

  if (strcmp(cmd, "HELP") == 0) {
    Serial.println("TIME");
    Serial.println("SETTIME <unix-utc>");
    Serial.println("ADD <1-8> <name> <base32-secret>");
    Serial.println("DEL <1-8>");
    Serial.println("LIST");
    Serial.println("CAL");
    Serial.println("PULSE");
    return;
  }
  if (strcmp(cmd, "TIME") == 0) {
    if (!rtcOk) {
      Serial.println("ERR no rtc");
      return;
    }
    DateTime utc = rtc.now();
    DateTime local(utc.unixtime() + TZ_OFFSET_SEC);
    Serial.printf("UTC %lu %04d-%02d-%02d %02d:%02d:%02d lost %u\n",
                  (unsigned long)utc.unixtime(), utc.year(), utc.month(), utc.day(),
                  utc.hour(), utc.minute(), utc.second(), rtc.lostPower() ? 1 : 0);
    Serial.printf("LOCAL %04d-%02d-%02d %02d:%02d:%02d\n",
                  local.year(), local.month(), local.day(), local.hour(), local.minute(), local.second());
    return;
  }
  if (strcmp(cmd, "SETTIME") == 0) {
    char *value = nextToken(cursor);
    if (!rtcOk || value == nullptr) {
      Serial.println("ERR");
      return;
    }
    uint32_t unixTime = strtoul(value, nullptr, 10);
    if (unixTime < 1700000000UL) {
      Serial.println("ERR need unix seconds, try: date +%s");
      return;
    }
    rtc.adjust(DateTime(unixTime));
    Serial.println("OK");
    if (mode == Mode::Ready) {
      drawClock();
    }
    return;
  }
  if (strcmp(cmd, "LIST") == 0) {
    userList(Serial);
    return;
  }
  if (strcmp(cmd, "DEL") == 0) {
    char *value = nextToken(cursor);
    if (value == nullptr) {
      Serial.println("ERR");
      return;
    }
    int slot = atoi(value);
    if (!userDelete((uint8_t)slot)) {
      Serial.println("ERR");
      return;
    }
    Serial.println("OK");
    return;
  }
  if (strcmp(cmd, "ADD") == 0) {
    char *slotText = nextToken(cursor);
    char *name = nextToken(cursor);
    while (*cursor == ' ') {
      ++cursor;
    }
    if (slotText == nullptr || name == nullptr || *cursor == '\0') {
      Serial.println("ERR ADD <slot> <name> <base32>");
      return;
    }
    uint8_t secret[KEY_MAX];
    int keyLen = base32Decode(cursor, secret, sizeof(secret));
    int slot = atoi(slotText);
    if (keyLen < 8 || slot < 1 || slot > MAX_USERS) {
      Serial.println("ERR secret");
      return;
    }
    if (!userSave((uint8_t)slot, name, secret, (uint8_t)keyLen)) {
      Serial.println("ERR");
      return;
    }
    Serial.printf("OK %d %s (%d bytes)\n", slot, name, keyLen);
    return;
  }
  if (strcmp(cmd, "CAL") == 0) {
    startCal();
    Serial.println("OK");
    return;
  }
  if (strcmp(cmd, "PULSE") == 0) {
    unlockUntil = millis() + UNLOCK_MS;
    setRelay(true);
    Serial.println("OK");
    return;
  }
  Serial.println("ERR unknown, type HELP");
}

static void serviceSerial() {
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

static void enterLockoutIfNeeded() {
  if (mode != Mode::Result || !deadlineReached(resultUntil)) {
    return;
  }
  clearEntry();
  if (fails >= MAX_FAILS) {
    mode = Mode::Lockout;
    lockoutUntil = millis() + LOCKOUT_MS;
    drawLockout();
    return;
  }
  mode = Mode::Ready;
  drawReady();
}

void setup() {
  pinMode(PIN_RELAY, OUTPUT);
  setRelay(false);
  pinMode(PIN_TFT_CS, OUTPUT);
  pinMode(PIN_TFT_DC, OUTPUT);
  pinMode(PIN_TOUCH_CS, OUTPUT);
  digitalWrite(PIN_TFT_CS, HIGH);
  digitalWrite(PIN_TFT_DC, HIGH);
  digitalWrite(PIN_TOUCH_CS, HIGH);

  Serial.begin(115200);
  delay(50);
  WiFi.mode(WIFI_OFF);
  WiFi.forceSleepBegin();

  storageBegin();
  layoutKeys();
  Wire.begin(PIN_SDA, PIN_SCL);
  rtcOk = rtc.begin();

  Serial.printf("TOTP self-test %s\n", totpSelfTest() ? "OK" : "FAIL");
  Serial.printf("RTC %s\n", rtcOk ? "OK" : "missing");
  if (rtcOk && rtc.lostPower()) {
    Serial.println("Clock stopped. SETTIME <unix-utc>");
  }
  Serial.println("Type HELP");

  tft.begin(TFT_SPI_HZ);
  tft.setRotation(TFT_ROTATION);
  touch.begin();
  touch.setRotation(0);
  digitalWrite(PIN_TFT_CS, HIGH);
  digitalWrite(PIN_TOUCH_CS, HIGH);
  setRelay(false);

  if (!calLoad(cal)) {
    startCal();
  } else {
    mode = Mode::Ready;
    drawReady();
  }
  lastTick = millis();
}

void loop() {
  serviceRelay();
  serviceSerial();

  if (mode == Mode::Calibrate) {
    serviceCal();
    return;
  }

  enterLockoutIfNeeded();

  if (mode == Mode::Lockout) {
    if (deadlineReached(lockoutUntil)) {
      fails = 0;
      mode = Mode::Ready;
      clearEntry();
      drawReady();
    } else if (millis() - lastTick > 1000) {
      lastTick = millis();
      drawLockout();
    }
    return;
  }

  if (mode == Mode::Result) {
    return;
  }

  if (rtcOk && millis() - lastTick > 1000) {
    lastTick = millis();
    drawClock();
  }
  serviceTouch();
}
