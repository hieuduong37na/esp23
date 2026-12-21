#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <Adafruit_ST7789.h>

struct PinProfile {
  const char* name;
  int8_t sck;
  int8_t mosi;
  int8_t cs;   // -1 nếu CS nối cứng xuống GND
  int8_t dc;
  int8_t rst;  // -1 nếu RST nối cứng vào chân Reset chung
};

// 16 sơ đồ chân SPI phổ biến nhất trên bo tích hợp ESP32-C3 liền màn hình
const PinProfile profiles[] = {
  {"P1",  4, 6,  7,  3, 10},
  {"P2",  4, 6,  7,  2, 10},
  {"P3",  4, 6, 10,  2,  3},
  {"P4",  4, 6,  5,  3,  2},
  {"P5",  4, 6,  7,  5, 10},
  {"P6",  6, 7, 10,  2,  3},
  {"P7",  6, 7, 10,  8,  3},
  {"P8",  6, 7,  5,  4,  3},
  {"P9",  6, 7, 10,  2, -1},
  {"P10", 2, 3,  7,  6, 10},
  {"P11", 2, 3, 10,  6,  7},
  {"P12", 2, 3,  6, 10,  7},
  {"P13", 1, 0,  7,  2, 10},
  {"P14", 5, 6,  7,  4,  3},
  {"P15", 4, 6, -1,  2,  3},
  {"P16", 6, 7, -1,  2,  3}
};
const int profileCount = sizeof(profiles) / sizeof(profiles[0]);

void releasePins(const PinProfile& p) {
  SPI.end();
  int8_t pins[] = {p.sck, p.mosi, p.cs, p.dc, p.rst};
  for (int i = 0; i < 5; i++) {
    if (pins[i] >= 0) pinMode(pins[i], INPUT);
  }
}

void drawTestScreen(Adafruit_GFX* gfx, const char* profName, const char* drvName) {
  gfx->fillScreen(0xF800);                 // Nền đỏ
  gfx->fillRect(10, 10, 220, 100, 0x001F); // Khung xanh dương
  gfx->setTextColor(0xFFFF);               // Chữ trắng
  gfx->setTextSize(4);
  gfx->setCursor(25, 22);
  gfx->print(profName);
  gfx->setTextSize(3);
  gfx->setCursor(25, 68);
  gfx->print(drvName);
}

void waitOrPause(const char* profName, const char* drvName) {
  unsigned long start = millis();
  while (millis() - start < 1500) {
    if (digitalRead(9) == LOW) {
      Serial.printf(">>> TAM DUNG TAI: %s - %s (Tha nut BOOT de quet tiep)\n", profName, drvName);
      while (digitalRead(9) == LOW) delay(50);
    }
    delay(20);
  }
}

void testST7789(const PinProfile& p) {
  Serial.printf("[%s - ST7789] SCK=%d MOSI=%d CS=%d DC=%d RST=%d\n",
                p.name, p.sck, p.mosi, p.cs, p.dc, p.rst);
  SPI.begin(p.sck, -1, p.mosi, p.cs);
  Adafruit_ST7789* tft = new Adafruit_ST7789(&SPI, p.cs, p.dc, p.rst);
  if (p.cs < 0) tft->init(240, 320, SPI_MODE3);
  else tft->init(240, 320);
  tft->setSPISpeed(20000000);
  drawTestScreen(tft, p.name, "ST7789");
  delete tft;
  waitOrPause(p.name, "ST7789");
  releasePins(p);
}

void testILI9341(const PinProfile& p) {
  Serial.printf("[%s - ILI9341] SCK=%d MOSI=%d CS=%d DC=%d RST=%d\n",
                p.name, p.sck, p.mosi, p.cs, p.dc, p.rst);
  SPI.begin(p.sck, -1, p.mosi, p.cs);
  Adafruit_ILI9341* tft = new Adafruit_ILI9341(&SPI, p.dc, p.cs, p.rst);
  tft->begin(20000000);
  drawTestScreen(tft, p.name, "ILI9341");
  delete tft;
  waitOrPause(p.name, "ILI9341");
  releasePins(p);
}

void setup() {
  Serial.begin(115200);
  pinMode(9, INPUT_PULLUP);
  delay(2000);
  Serial.println("=== BAT DAU QUET 16 SO DO CHAN SPI ===");
}

void loop() {
  for (int i = 0; i < profileCount; i++) {
    testST7789(profiles[i]);
    testILI9341(profiles[i]);
  }
  Serial.println("--- Het 1 vong, quet lai sau 2 giay ---");
  delay(2000);
}
