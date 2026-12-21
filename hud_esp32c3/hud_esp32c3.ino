/*
  HUD ESP32-C3 + TFT ST7789: ngay gio, chi duong, canh bao toc do
  App: Chronos (Android). Thu vien: ChronosESP32 (kem NimBLE-Arduino, ESP32Time),
  Adafruit GFX, Adafruit ST7735 and ST7789.

  Nut BOOT: nhan ngan = doi gioi han toc do; giu > 1 giay = lat hinh.
*/
#include <SPI.h>
#include <Preferences.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <ChronosESP32.h>

#define PIN_SCLK 2
#define PIN_MOSI 3
#define PIN_CS   7
#define PIN_DC   4
#define PIN_RST  5
#define PIN_BTN  9

const int WARN_MARGIN = 5;
const uint32_t SPEED_TIMEOUT = 10000;

#define C_BLACK  0x0000
#define C_WHITE  0xFFFF
#define C_RED    0xF800
#define C_GREEN  0x07E0
#define C_YELLOW 0xFFE0
#define C_CYAN   0x07FF
#define C_GRAY   0x7BEF

Adafruit_ST7789 tft(&SPI, PIN_CS, PIN_DC, PIN_RST);
ChronosESP32 watch("HUD-C3");
Preferences prefs;

const int LIMITS[] = {0, 30, 40, 50, 60, 70, 80, 90, 100, 120};
const int N_LIMITS = sizeof(LIMITS) / sizeof(LIMITS[0]);

volatile int speedKmh = 0, limitKmh = 0;
volatile uint32_t lastSpeed = 0;
volatile bool hasSpeed = false, navDirty = true, iconDirty = false;
uint8_t mirrorMode = 0;
bool forceRedraw = true;

// ================== DU LIEU TU APP ==================
void setSpeed(int v) {
  speedKmh = constrain(v, 0, 199);
  lastSpeed = millis();
  hasSpeed = true;
}

void configCB(Config config, uint32_t a, uint32_t b) {
  if (config == CF_NAV_DATA) {
    navDirty = true;
    Navigation nav = watch.getNavigation();
    Serial.printf("title=%s | dir=%s | speed=%s\n",
                  nav.title.c_str(), nav.directions.c_str(), nav.speed.c_str());
    if (nav.active && nav.speed.length() && isDigit(nav.speed[0]))
      setSpeed(nav.speed.toInt());
  }
  if (config == CF_NAV_ICON && a == 2) iconDirty = true;   // du 3 goi icon
}

// Lenh chu tu app HUD: "65,50", "65", "L:50", "T:<gio dia phuong, epoch>"
bool parseText(const uint8_t* data, int len) {
  if (len < 1 || len > 14 || !data[0] || !strchr("0123456789LST", data[0])) return false;
  for (int i = 0; i < len; i++)
    if (!data[i] || !strchr("0123456789,LST: \r\n", data[i])) return false;   // goi Chronos
  String str;
  for (int i = 0; i < len; i++) str += (char)data[i];
  str.trim();
  if (str.startsWith("T:")) { watch.setTime(strtoul(str.c_str() + 2, nullptr, 10)); return true; }
  if (str.startsWith("L:")) { limitKmh = constrain((int)str.substring(2).toInt(), 0, 199); return true; }
  if (str.startsWith("S:")) str = str.substring(2);
  if (!str.length() || !isDigit(str[0])) return true;
  int comma = str.indexOf(',');
  if (comma >= 0) limitKmh = constrain((int)str.substring(comma + 1).toInt(), 0, 199);
  setSpeed(str.toInt());
  return true;
}

void rawCB(uint8_t* data, int len) {
  // Thu vien Chronos coi byte dau la so thu tu goi; chu so ASCII se ghi tran bo dem.
  // Dat ve 0 sau khi doc de thu vien ghi vao vung hop le.
  if (parseText(data, len)) data[0] = 0;
}

// Font mac dinh khong co tieng Viet -> bo dau
String boDau(const String& in) {
  static const char L1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
  String out;
  for (unsigned i = 0; i < in.length(); ) {
    uint8_t c = in[i];
    uint32_t cp = c;
    int n = 1;
    if ((c & 0xE0) == 0xC0)      { cp = c & 0x1F; n = 2; }
    else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; n = 3; }
    else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; n = 4; }
    for (int k = 1; k < n && i + k < in.length(); k++) cp = (cp << 6) | (in[i + k] & 0x3F);
    i += n;

    char r = 0;
    if (cp < 128) r = cp;
    else if (cp >= 0xC0 && cp <= 0xFF) r = L1[cp - 0xC0];
    else if (cp == 0x102) r = 'A'; else if (cp == 0x103) r = 'a';
    else if (cp == 0x110) r = 'D'; else if (cp == 0x111) r = 'd';
    else if (cp == 0x128) r = 'I'; else if (cp == 0x129) r = 'i';
    else if (cp == 0x168 || cp == 0x1AF) r = 'U'; else if (cp == 0x169 || cp == 0x1B0) r = 'u';
    else if (cp == 0x1A0) r = 'O'; else if (cp == 0x1A1) r = 'o';
    else if (cp >= 0x1EA0 && cp <= 0x1EF9) {
      if      (cp <= 0x1EB7) r = 'A';
      else if (cp <= 0x1EC7) r = 'E';
      else if (cp <= 0x1ECB) r = 'I';
      else if (cp <= 0x1EE3) r = 'O';
      else if (cp <= 0x1EF1) r = 'U';
      else r = 'Y';
      if (cp & 1) r += 32;                       // ma le = chu thuong
    }
    else if (cp >= 0x300 && cp <= 0x36F) continue;  // dau to hop
    else r = ' ';
    out += r;
  }
  return out;
}

// ================== HIEN THI ==================
void textAt(int x, int y, int size, uint16_t color, const String& s) {
  tft.setTextSize(size);
  tft.setTextColor(color, C_BLACK);
  tft.setCursor(x, y);
  tft.print(s);
}

void drawDigit(int x, int y, int digit, uint16_t color) {
  static const uint8_t SEG[10] = {0x3F,0x06,0x5B,0x4F,0x66,0x6D,0x7D,0x07,0x7F,0x6F};
  const int W = 46, H = 86, T = 10, V = (H - 3 * T) / 2;
  uint8_t m = digit >= 0 ? SEG[digit] : (digit == -2 ? 0x40 : 0);
  const int r[7][4] = {
    {x + T, y, W - 2*T, T},             {x + W - T, y + T, T, V},
    {x + W - T, y + 2*T + V, T, V},     {x + T, y + H - T, W - 2*T, T},
    {x, y + 2*T + V, T, V},             {x, y + T, T, V},
    {x + T, y + T + V, W - 2*T, T}
  };
  for (int i = 0; i < 7; i++)
    tft.fillRoundRect(r[i][0], r[i][1], r[i][2], r[i][3], 3, (m & (1 << i)) ? color : C_BLACK);
}

void drawSpeed(int v, uint16_t color) {
  int d[3] = {-2, -2, -2};
  if (v >= 0) {
    d[0] = v >= 100 ? v / 100 : -1;
    d[1] = v >= 10 ? (v / 10) % 10 : -1;
    d[2] = v % 10;
  }
  for (int i = 0; i < 3; i++) drawDigit(12 + i * 56, 38, d[i], color);
}

void drawLimit(int limit) {
  const int cx = 255, cy = 81;
  tft.fillCircle(cx, cy, 43, C_RED);
  tft.fillCircle(cx, cy, 34, C_BLACK);
  String s = limit > 0 ? String(limit) : String("--");
  int size = s.length() > 2 ? 3 : 4;
  textAt(cx - s.length() * 3 * size, cy - 4 * size, size, C_WHITE, s);
}

void drawClock() {
  static String last;
  char buf[24] = "--:--  --/--/----";
  if (watch.getYear() >= 2024)                  // app da dong bo gio
    snprintf(buf, sizeof(buf), "%02d:%02d  %02d/%02d/%04d",
             (int)watch.getHour(true), (int)watch.getMinute(),
             (int)watch.getDay(), (int)watch.getMonth() + 1, (int)watch.getYear());
  if (!forceRedraw && last == buf) return;
  last = buf;
  textAt(44, 6, 2, C_CYAN, buf);
}

void drawIcon(const Navigation& nav) {          // 48x48 phong len 72x72
  uint16_t line[72];
  for (int dy = 0; dy < 72; dy++) {
    int y = dy * 2 / 3;
    for (int dx = 0; dx < 72; dx++) {
      int x = dx * 2 / 3;
      bool on = nav.hasIcon && ((nav.icon[(y * 48 + x) / 8] >> (7 - x % 8)) & 1);
      line[dx] = on ? C_WHITE : C_BLACK;
    }
    tft.drawRGBBitmap(4, 164 + dy, line, 72, 1);
  }
}

void drawNav() {
  Navigation nav = watch.getNavigation();
  tft.fillRect(0, 162, 320, 78, C_BLACK);
  if (!nav.active) {
    textAt(40, 192, 2, C_GRAY, "Chua co chi duong");
    return;
  }
  drawIcon(nav);
  tft.setTextWrap(false);
  textAt(84, 163, 3, C_YELLOW, boDau(nav.title).substring(0, 13));
  String dir = boDau(nav.directions);
  dir.replace("\n", " ");
  textAt(84, 190, 2, C_WHITE, dir.substring(0, 19));
  if (dir.length() > 19) textAt(84, 207, 2, C_WHITE, dir.substring(19, 38));
  String total = boDau(nav.distance + " " + (nav.eta.length() ? nav.eta : nav.duration));
  textAt(84, 225, 1, C_GRAY, total.substring(0, 38));
}

void updateScreen() {
  static int oSpeed, oLimit, oState;
  static bool oConn, oBlink;

  int limit = limitKmh;
  bool fresh = hasSpeed && (millis() - lastSpeed < SPEED_TIMEOUT);
  int speed = fresh ? speedKmh : -1;
  int state = 0;                                  // 0 mat du lieu, 1 ok, 2 gan, 3 qua
  if (fresh) {
    state = 1;
    if (limit > 0 && speed > limit) state = 3;
    else if (limit > 0 && speed >= limit - WARN_MARGIN) state = 2;
  }
  bool blink = state == 3 && (millis() / 300) % 2;
  bool conn = watch.isConnected();
  bool all = forceRedraw;

  if (all || conn != oConn) {
    tft.fillCircle(16, 13, 7, conn ? C_GREEN : C_GRAY);
    navDirty = true;
  }
  drawClock();
  if (all || limit != oLimit) drawLimit(limit);
  if (all || speed != oSpeed || state != oState)
    drawSpeed(speed, state == 3 ? C_RED : state == 2 ? C_YELLOW : state == 1 ? C_GREEN : C_GRAY);
  if (all || state != oState || blink != oBlink) {
    uint16_t bg = (state == 3 && !blink) ? C_RED : state == 2 ? C_YELLOW : C_BLACK;
    tft.fillRect(0, 132, 320, 26, bg);
    const char* msg = state == 3 ? "QUA TOC DO!" : state == 2 ? "CHU Y TOC DO"
                    : state == 1 ? "km/h" : "CHUA CO TOC DO";
    tft.setTextSize(2);
    tft.setTextColor(state == 2 ? C_BLACK : state == 3 ? C_WHITE : C_GRAY, bg);
    tft.setCursor(160 - strlen(msg) * 6, 137);
    tft.print(msg);
  }
  if (all || navDirty || iconDirty) {
    navDirty = iconDirty = false;
    drawNav();
  }
  forceRedraw = false;
  oSpeed = speed; oLimit = limit; oState = state;
  oConn = conn;   oBlink = blink;
}

// ================== CHINH ==================
void applyMirror() {
  uint8_t m = 0xA0;
  if (mirrorMode == 1) m ^= 0x80;
  if (mirrorMode == 2) m ^= 0x40;
  tft.sendCommand(0x36, &m, 1);
  tft.fillScreen(C_BLACK);
  forceRedraw = true;
}

void handleButton() {
  static bool last = HIGH;
  static uint32_t down = 0;
  bool b = digitalRead(PIN_BTN);
  if (last == HIGH && b == LOW) down = millis();
  if (last == LOW && b == HIGH && millis() - down > 30) {
    if (millis() - down > 1000) {
      mirrorMode = (mirrorMode + 1) % 3;
      prefs.putUChar("mirror", mirrorMode);
      applyMirror();
    } else {
      int i = 0;
      while (i < N_LIMITS && LIMITS[i] <= limitKmh) i++;
      limitKmh = LIMITS[i % N_LIMITS];
      prefs.putInt("limit", limitKmh);
    }
  }
  last = b;
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BTN, INPUT_PULLUP);

  SPI.begin(PIN_SCLK, -1, PIN_MOSI, -1);
  tft.init(240, 320);
  tft.setSPISpeed(20000000);
  tft.setRotation(1);
  tft.invertDisplay(true);

  prefs.begin("hud", false);
  mirrorMode = prefs.getUChar("mirror", 0) % 3;
  limitKmh = prefs.getInt("limit", 0);
  applyMirror();

  // Thong bao khoi dong: cho biet chuong trinh dung o buoc nao
  textAt(10, 20, 2, C_WHITE, "1. Man hinh OK");
  delay(1500);
  Serial.printf("1. Man hinh OK, reset reason=%d\n", (int)esp_reset_reason());
  textAt(10, 50, 2, C_WHITE, "2. Dang bat BLE...");

  watch.setConfigurationCallback(configCB);
  watch.setRawDataCallback(rawCB);
  watch.begin();
  watch.set24Hour(true);

  Serial.println("3. BLE OK");
  textAt(10, 80, 2, C_GREEN, "3. BLE OK");
  delay(1500);
  tft.fillScreen(C_BLACK);
}

void loop() {
  watch.loop();
  handleButton();
  updateScreen();
  delay(20);
}
