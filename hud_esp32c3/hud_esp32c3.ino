/*
  HUD mini canh bao toc do qua BLE
  Mach: LuatOS CORE-ESP32-C3 (4MB) + TFT 2.4" 240x320 SPI
  Thu vien: Adafruit GFX, Adafruit ST7735 and ST7789, Adafruit ILI9341

  Du lieu gui qua BLE (hoac Serial 115200), ket thuc moi lenh la 1 lan gui:
    65,50   -> toc do 65, gioi han 50
    65      -> chi cap nhat toc do
    L:80    -> chi cap nhat gioi han (0 = khong ro)
  Nut BOOT: doi che do lat hinh (thuong / lat ngang / lat doc).
*/
#include <SPI.h>
#include <Preferences.h>
#include <Adafruit_GFX.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLE2902.h>

// ================== CAU HINH ==================
#define USE_ILI9341 0      // 0 = ST7789, 1 = ILI9341
#define TFT_INVERT  0      // doi thanh 1 neu mau bi am ban

// Suy ra tu cac chan da han tren mach. Hay do thong mach de xac nhan.
#define PIN_SCLK 2         // CLK
#define PIN_MOSI 3         // SDA
#define PIN_CS   7         // CS
#define PIN_DC   5         // A0   (man trang/den: thu doi DC <-> RST)
#define PIN_RST  4         // REST
// BLK khong noi GPIO: den nen cap thang qua mach

#define PIN_BTN    9       // nut BOOT
#define PIN_BUZZER -1      // -1 = khong dung; gan coi chip active thi dat vd. 10

const int WARN_MARGIN = 5;            // vang khi cach gioi han <= 5 km/h
const uint32_t DATA_TIMEOUT = 5000;   // ms khong co du lieu -> "---"

#if USE_ILI9341
  #include <Adafruit_ILI9341.h>
  Adafruit_ILI9341 tft(&SPI, PIN_DC, PIN_CS, PIN_RST);
  const uint8_t MADCTL_BASE = 0x28;
#else
  #include <Adafruit_ST7789.h>
  Adafruit_ST7789 tft(&SPI, PIN_CS, PIN_DC, PIN_RST);
  const uint8_t MADCTL_BASE = 0xA0;
#endif

// Nordic UART Service
#define SERVICE_UUID "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define RX_UUID      "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"
#define TX_UUID      "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"

#define C_BLACK  0x0000
#define C_WHITE  0xFFFF
#define C_RED    0xF800
#define C_GREEN  0x07E0
#define C_YELLOW 0xFFE0
#define C_GRAY   0x7BEF

volatile int speedKmh = 0;
volatile int limitKmh = 0;
volatile uint32_t lastData = 0;
volatile bool hasSpeed = false;
volatile bool connected = false;

Preferences prefs;
uint8_t mirrorMode = 0;
bool forceRedraw = true;

// ================== NHAN DU LIEU ==================
void parseCommand(String s) {
  s.trim();
  s.toUpperCase();
  if (s.length() == 0) return;

  if (s.startsWith("L:")) {
    limitKmh = constrain((int)s.substring(2).toInt(), 0, 199);
    return;
  }
  if (s.startsWith("S:")) s = s.substring(2);
  if (s.length() == 0 || !isDigit(s[0])) return;   // bo qua du lieu rac

  int comma = s.indexOf(',');
  speedKmh = constrain((int)s.toInt(), 0, 199);
  if (comma >= 0) limitKmh = constrain((int)s.substring(comma + 1).toInt(), 0, 199);
  lastData = millis();
  hasSpeed = true;
}

class ServerCB : public BLEServerCallbacks {
  void onConnect(BLEServer*) override { connected = true; }
  void onDisconnect(BLEServer*) override {
    connected = false;
    BLEDevice::startAdvertising();
  }
};

class RxCB : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    String v = c->getValue().c_str();
    parseCommand(v);
  }
};

void setupBLE() {
  BLEDevice::init("HUD-C3");
  BLEServer* server = BLEDevice::createServer();
  server->setCallbacks(new ServerCB());
  BLEService* service = server->createService(SERVICE_UUID);

  BLECharacteristic* tx = service->createCharacteristic(
      TX_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  tx->addDescriptor(new BLE2902());

  BLECharacteristic* rx = service->createCharacteristic(
      RX_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  rx->setCallbacks(new RxCB());

  service->start();
  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SERVICE_UUID);
  adv->setScanResponse(true);
  BLEDevice::startAdvertising();
}

// ================== HIEN THI ==================
void applyMirror() {
  uint8_t m = MADCTL_BASE;
  if (mirrorMode == 1) m ^= 0x80;   // lat ngang
  if (mirrorMode == 2) m ^= 0x40;   // lat doc (phan chieu len kinh)
  tft.sendCommand(0x36, &m, 1);
  tft.fillScreen(C_BLACK);
  forceRedraw = true;
}

// Chu so 7 doan; digit = -1: xoa, -2: dau gach
void drawDigit(int x, int y, int digit, uint16_t color) {
  static const uint8_t SEG[10] = {0x3F,0x06,0x5B,0x4F,0x66,0x6D,0x7D,0x07,0x7F,0x6F};
  const int W = 60, H = 120, T = 13, V = (H - 3 * T) / 2;
  uint8_t m = digit >= 0 ? SEG[digit] : (digit == -2 ? 0x40 : 0);
  const int r[7][4] = {
    {x + T,     y,             W - 2 * T, T},  // a
    {x + W - T, y + T,         T,         V},  // b
    {x + W - T, y + 2 * T + V, T,         V},  // c
    {x + T,     y + H - T,     W - 2 * T, T},  // d
    {x,         y + 2 * T + V, T,         V},  // e
    {x,         y + T,         T,         V},  // f
    {x + T,     y + T + V,     W - 2 * T, T}   // g
  };
  for (int i = 0; i < 7; i++)
    tft.fillRoundRect(r[i][0], r[i][1], r[i][2], r[i][3], 4,
                      (m & (1 << i)) ? color : C_BLACK);
}

void drawSpeed(int v, uint16_t color) {   // v < 0: mat du lieu
  int d[3] = {-2, -2, -2};
  if (v >= 0) {
    d[0] = v >= 100 ? v / 100 : -1;
    d[1] = v >= 10 ? (v / 10) % 10 : -1;
    d[2] = v % 10;
  }
  for (int i = 0; i < 3; i++) drawDigit(6 + i * 70, 52, d[i], color);
}

void centerText(const char* s, int cx, int cy, int size, uint16_t fg, uint16_t bg) {
  tft.setTextSize(size);
  tft.setTextColor(fg, bg);
  tft.setCursor(cx - (int)strlen(s) * 3 * size, cy - 4 * size);
  tft.print(s);
}

void drawLimit(int limit) {
  const int cx = 266, cy = 112;
  tft.fillCircle(cx, cy, 52, C_RED);
  tft.fillCircle(cx, cy, 42, C_BLACK);
  char buf[5];
  if (limit > 0) snprintf(buf, sizeof(buf), "%d", limit);
  else strcpy(buf, "--");
  centerText(buf, cx, cy, strlen(buf) > 2 ? 4 : 5, C_WHITE, C_BLACK);
}

void drawBanner(const char* msg, uint16_t fg, uint16_t bg) {
  tft.fillRect(0, 194, 320, 46, bg);
  centerText(msg, 160, 217, 3, fg, bg);
}

void updateScreen() {
  static int oSpeed, oLimit, oState;
  static bool oConn, oBlink;

  int limit = limitKmh;
  bool fresh = hasSpeed && (millis() - lastData < DATA_TIMEOUT);
  int speed = fresh ? speedKmh : -1;

  // 0: mat du lieu, 1: an toan, 2: gan gioi han, 3: qua toc do
  int state = 0;
  if (fresh) {
    state = 1;
    if (limit > 0 && speed > limit) state = 3;
    else if (limit > 0 && speed >= limit - WARN_MARGIN) state = 2;
  }
  bool blink = state == 3 && (millis() / 300) % 2;
  bool conn = connected;
  bool all = forceRedraw;
  forceRedraw = false;

  if (all) {
    tft.setTextSize(2);
    tft.setTextColor(C_GRAY, C_BLACK);
    tft.setCursor(91, 176);
    tft.print("km/h");
  }
  if (all || conn != oConn) {
    tft.fillCircle(14, 16, 7, conn ? C_GREEN : C_GRAY);
    tft.setTextSize(2);
    tft.setTextColor(C_WHITE, C_BLACK);
    tft.setCursor(30, 9);
    tft.print(conn ? "BLE OK     " : "Cho BLE... ");
  }
  if (all || limit != oLimit) drawLimit(limit);
  if (all || speed != oSpeed || state != oState) {
    uint16_t c = state == 3 ? C_RED : state == 2 ? C_YELLOW : state == 1 ? C_GREEN : C_GRAY;
    drawSpeed(speed, c);
  }
  if (all || state != oState || blink != oBlink) {
    if (state == 3)      drawBanner("QUA TOC DO!", C_WHITE, blink ? C_BLACK : C_RED);
    else if (state == 2) drawBanner("CHU Y", C_BLACK, C_YELLOW);
    else if (state == 1) drawBanner("AN TOAN", C_GREEN, C_BLACK);
    else                 drawBanner("KHONG CO DU LIEU", C_GRAY, C_BLACK);
  }
#if PIN_BUZZER >= 0
  digitalWrite(PIN_BUZZER, state == 3 && !blink);
#endif

  oSpeed = speed; oLimit = limit; oState = state;
  oConn = conn;   oBlink = blink;
}

// ================== CHINH ==================
void setup() {
  Serial.begin(115200);
  Serial.setTimeout(30);
  pinMode(PIN_BTN, INPUT_PULLUP);
#if PIN_BUZZER >= 0
  pinMode(PIN_BUZZER, OUTPUT);
#endif

  SPI.begin(PIN_SCLK, -1, PIN_MOSI, PIN_CS);
#if USE_ILI9341
  tft.begin(40000000);
#else
  tft.init(240, 320);
  tft.setSPISpeed(40000000);
#endif
  tft.setRotation(1);               // ngang 320x240
  tft.invertDisplay(TFT_INVERT);

  prefs.begin("hud", false);
  mirrorMode = prefs.getUChar("mirror", 0) % 3;
  applyMirror();

  setupBLE();
}

void loop() {
  if (Serial.available()) parseCommand(Serial.readStringUntil('\n'));

  static bool lastBtn = HIGH;
  bool btn = digitalRead(PIN_BTN);
  if (lastBtn == HIGH && btn == LOW) {
    mirrorMode = (mirrorMode + 1) % 3;
    prefs.putUChar("mirror", mirrorMode);
    applyMirror();
  }
  lastBtn = btn;

  updateScreen();
  delay(30);
}
