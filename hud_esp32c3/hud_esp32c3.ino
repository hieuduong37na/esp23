/*
  HUD ESP32-C3 + TFT ST7789: ngay gio, chi duong, canh bao toc do
  Dung voi app Android "HUD Speed". Thu vien: Adafruit GFX, Adafruit ST7735 and ST7789.
  Nut BOOT: nhan ngan = doi gioi han toc do; giu > 1 giay = lat hinh.

  Giao thuc (moi lenh 1 dong, ket thuc '\n'):
    S:65,50  toc do, gioi han      L:50  gioi han      T:<epoch gio dia phuong>
    N:khoang cach|duong|tong       (N: rong = het chi duong)
    I:<576 ky tu hex>              icon mui ten 48x48
*/
#include <SPI.h>
#include <Preferences.h>
#include <sys/time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/stream_buffer.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <BLEDevice.h>
#include <BLEServer.h>

#define PIN_SCLK 2
#define PIN_MOSI 3
#define PIN_CS   7
#define PIN_DC   4
#define PIN_RST  5
#define PIN_BTN  9

#define SERVICE_UUID "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define RX_UUID      "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"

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
Preferences prefs;

const int LIMITS[] = {0, 30, 40, 50, 60, 70, 80, 90, 100, 120};
const int N_LIMITS = sizeof(LIMITS) / sizeof(LIMITS[0]);

volatile int speedKmh = 0, limitKmh = 0;
volatile uint32_t lastSpeed = 0;
volatile bool hasSpeed = false, navDirty = true;
uint8_t mirrorMode = 0;
bool forceRedraw = true;

StreamBufferHandle_t rxStream;
volatile bool connected = false;
String navTitle, navRoad, navTotal;
uint8_t navIcon[288];
bool hasIcon = false;

// ================== DU LIEU TU APP ==================
void setSpeed(int v) {
  speedKmh = constrain(v, 0, 199);
  lastSpeed = millis();
  hasSpeed = true;
}

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return 0;
}

void handleLine(const String& line) {
  if (line.length() < 2 || line[1] != ':') return;
  String v = line.substring(2);
  switch (line[0]) {
    case 'S': {
      int comma = v.indexOf(',');
      if (comma >= 0) limitKmh = constrain((int)v.substring(comma + 1).toInt(), 0, 199);
      setSpeed(v.toInt());
      break;
    }
    case 'L': limitKmh = constrain((int)v.toInt(), 0, 199); break;
    case 'T': {
      struct timeval tv = { (time_t)strtoul(v.c_str(), nullptr, 10), 0 };
      settimeofday(&tv, nullptr);
      break;
    }
    case 'N': {
      int a = v.indexOf('|'), b = v.indexOf('|', a + 1);
      if (a < 0 || b < 0) { navTitle = navRoad = navTotal = ""; hasIcon = false; }
      else {
        navTitle = v.substring(0, a);
        navRoad  = v.substring(a + 1, b);
        navTotal = v.substring(b + 1);
      }
      navDirty = true;
      break;
    }
    case 'I':
      if (v.length() == 576) {
        for (int i = 0; i < 288; i++) navIcon[i] = (hexVal(v[2 * i]) << 4) | hexVal(v[2 * i + 1]);
        hasIcon = true;
        navDirty = true;
      }
      break;
  }
}

void readBLE() {
  static String line;
  char c;
  while (xStreamBufferReceive(rxStream, &c, 1, 0) == 1) {
    if (c == '\n') { handleLine(line); line = ""; }
    else if (line.length() < 700) line += c;
  }
}

class ServerCB : public BLEServerCallbacks {
  void onConnect(BLEServer*) override { connected = true; }
  void onDisconnect(BLEServer*) override {
    connected = false;
    xStreamBufferSend(rxStream, "\n", 1, 0);   // bo dong dang do
    BLEDevice::startAdvertising();
  }
};

class RxCB : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* ch) override {
    String v = ch->getValue();
    xStreamBufferSend(rxStream, v.c_str(), v.length(), pdMS_TO_TICKS(100));
  }
};

void setupBLE() {
  BLEDevice::init("HUD-C3");
  BLEDevice::setMTU(185);
  BLEServer* server = BLEDevice::createServer();
  server->setCallbacks(new ServerCB());
  BLEService* service = server->createService(SERVICE_UUID);
  BLECharacteristic* rx = service->createCharacteristic(
      RX_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  rx->setCallbacks(new RxCB());
  service->start();
  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SERVICE_UUID);
  adv->setScanResponse(true);
  BLEDevice::startAdvertising();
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
  time_t now = time(nullptr);
  if (now > 1700000000) {                       // app da dong bo gio
    struct tm t;
    gmtime_r(&now, &t);
    strftime(buf, sizeof(buf), "%H:%M  %d/%m/%Y", &t);
  }
  if (!forceRedraw && last == buf) return;
  last = buf;
  textAt(44, 6, 2, C_CYAN, buf);
}

void drawIcon() {                               // 48x48 phong len 72x72
  uint16_t line[72];
  for (int dy = 0; dy < 72; dy++) {
    int y = dy * 2 / 3;
    for (int dx = 0; dx < 72; dx++) {
      int x = dx * 2 / 3;
      bool on = hasIcon && ((navIcon[(y * 48 + x) / 8] >> (7 - x % 8)) & 1);
      line[dx] = on ? C_WHITE : C_BLACK;
    }
    tft.drawRGBBitmap(4, 164 + dy, line, 72, 1);
  }
}

void drawNav() {
  tft.fillRect(0, 162, 320, 78, C_BLACK);
  if (!navTitle.length() && !navRoad.length()) {
    textAt(40, 192, 2, C_GRAY, "Chua co chi duong");
    return;
  }
  drawIcon();
  tft.setTextWrap(false);
  textAt(84, 163, 3, C_YELLOW, boDau(navTitle).substring(0, 13));
  String road = boDau(navRoad);
  road.replace("\n", " ");
  textAt(84, 190, 2, C_WHITE, road.substring(0, 19));
  if (road.length() > 19) textAt(84, 207, 2, C_WHITE, road.substring(19, 38));
  textAt(84, 225, 1, C_GRAY, boDau(navTotal).substring(0, 38));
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
  bool conn = connected;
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
  if (all || navDirty) {
    navDirty = false;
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
  rxStream = xStreamBufferCreate(2048, 1);

  SPI.begin(PIN_SCLK, -1, PIN_MOSI, -1);
  tft.init(240, 320);
  tft.setSPISpeed(20000000);
  tft.setRotation(1);
  tft.invertDisplay(true);

  prefs.begin("hud", false);
  mirrorMode = prefs.getUChar("mirror", 0) % 3;
  limitKmh = prefs.getInt("limit", 0);
  applyMirror();
  setupBLE();
}

void loop() {
  readBLE();
  handleButton();
  updateScreen();
  delay(10);
}
