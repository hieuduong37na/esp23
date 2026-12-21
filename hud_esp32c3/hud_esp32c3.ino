#include <SPI.h>

struct PinProfile {
  const char* name;
  int8_t sck;
  int8_t mosi;
  int8_t cs;   // -1 nếu CS nối cứng xuống GND
  int8_t dc;
  int8_t rst;  // -1 nếu RST nối cứng vào chân Reset chung
};

// Các chân GPIO an toàn trên ESP32-C3 (tránh Flash 12-17, USB 18-19, BOOT 9)
const int8_t safePins[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 20, 21};

// 32 sơ đồ chân mới thường gặp trên bo tích hợp & ESP32-C3 SuperMini
const PinProfile profiles[] = {
  {"M1",   4,  6,  7,  2,  3},
  {"M2",   4,  6,  7,  3,  2},
  {"M3",   4,  6,  7, 10,  3},
  {"M4",   4,  6,  7, 10,  2},
  {"M5",   4,  6,  7,  8, 10},
  {"M6",   4,  6,  7,  5,  3},
  {"M7",   4,  6, 10,  3,  2},
  {"M8",   4,  6, 10,  7,  3},
  {"M9",   4,  6, 10,  8,  3},
  {"M10",  4,  6,  5,  7, 10},
  {"M11",  4,  6,  7, 20, 21},
  {"M12",  4,  6, 10, 20, 21},
  {"M13",  4,  6,  7,  1,  0},
  {"M14",  4,  6,  7,  0,  1},
  {"M15",  4,  6,  2,  3,  1},
  {"M16",  6,  7, 10,  4,  5},
  {"M17",  6,  7, 10,  3,  2},
  {"M18",  6,  7,  5,  4,  8},
  {"M19",  6,  7,  5,  4, 10},
  {"M20",  6,  7,  4,  5, 10},
  {"M21",  6,  7,  2,  3, 10},
  {"M22",  6,  7, 20, 21, 10},
  {"M23",  2,  3,  5,  4,  1},
  {"M24",  2,  3,  4,  5,  6},
  {"M25",  2,  3, 10,  4,  5},
  {"M26",  1,  0,  4,  2,  3},
  {"M27",  0,  1,  2,  3,  4},
  {"M28",  5,  6,  7,  8, 10},
  {"M29",  8, 10,  7,  6,  5},
  {"M30",  3,  4,  5,  6,  7},
  {"M31",  4,  6, -1,  3,  2},
  {"M32",  2,  3, -1,  6, 10}
};
const int profileCount = sizeof(profiles) / sizeof(profiles[0]);

void pullUpAllSafePins() {
  for (size_t i = 0; i < sizeof(safePins); i++) {
    pinMode(safePins[i], INPUT_PULLUP);
  }
}

void writeCmd(int8_t dc, int8_t cs, uint8_t cmd) {
  digitalWrite(dc, LOW);
  if (cs >= 0) digitalWrite(cs, LOW);
  SPI.transfer(cmd);
  if (cs >= 0) digitalWrite(cs, HIGH);
}

void writeData(int8_t dc, int8_t cs, uint8_t data) {
  digitalWrite(dc, HIGH);
  if (cs >= 0) digitalWrite(cs, LOW);
  SPI.transfer(data);
  if (cs >= 0) digitalWrite(cs, HIGH);
}

void waitOrPause(const PinProfile& p) {
  unsigned long start = millis();
  while (millis() - start < 1000) {
    if (digitalRead(9) == LOW) {
      Serial.printf(">>> DUNG TAI [%s]: SCK=%d MOSI=%d CS=%d DC=%d RST=%d\n",
                    p.name, p.sck, p.mosi, p.cs, p.dc, p.rst);
      while (digitalRead(9) == LOW) delay(50);
    }
    delay(20);
  }
}

void testUniversalMIPI(const PinProfile& p) {
  Serial.printf("[%s] SCK=%d MOSI=%d CS=%d DC=%d RST=%d\n",
                p.name, p.sck, p.mosi, p.cs, p.dc, p.rst);

  // Kéo lên mức cao an toàn cho toàn bộ chân chưa dùng để tránh treo RST
  pullUpAllSafePins();

  if (p.rst >= 0) {
    pinMode(p.rst, OUTPUT);
    digitalWrite(p.rst, HIGH);
    delay(5);
    digitalWrite(p.rst, LOW);
    delay(20);
    digitalWrite(p.rst, HIGH);
    delay(120);
  }

  pinMode(p.dc, OUTPUT);
  if (p.cs >= 0) {
    pinMode(p.cs, OUTPUT);
    digitalWrite(p.cs, HIGH);
  }

  SPI.begin(p.sck, -1, p.mosi, p.cs);
  uint8_t spiMode = (p.cs < 0) ? SPI_MODE3 : SPI_MODE0;
  SPI.beginTransaction(SPISettings(10000000, MSBFIRST, spiMode));

  // Chuỗi lệnh chuẩn MIPI-DCS chung cho ILI9341 / ST7789 / ST7796 / ST7735 / GC9A01
  writeCmd(p.dc, p.cs, 0x01); // Software Reset
  delay(120);
  writeCmd(p.dc, p.cs, 0x11); // Sleep Out
  delay(120);
  writeCmd(p.dc, p.cs, 0x3A); // Pixel Format: 16-bit RGB565
  writeData(p.dc, p.cs, 0x55);
  writeCmd(p.dc, p.cs, 0x36); // Memory Access Control
  writeData(p.dc, p.cs, 0x00);
  writeCmd(p.dc, p.cs, 0x29); // Display ON
  delay(20);

  // Thiết lập vùng vẽ 240x320
  writeCmd(p.dc, p.cs, 0x2A);
  writeData(p.dc, p.cs, 0x00); writeData(p.dc, p.cs, 0x00);
  writeData(p.dc, p.cs, 0x00); writeData(p.dc, p.cs, 0xEF);
  writeCmd(p.dc, p.cs, 0x2B);
  writeData(p.dc, p.cs, 0x00); writeData(p.dc, p.cs, 0x00);
  writeData(p.dc, p.cs, 0x01); writeData(p.dc, p.cs, 0x3F);

  // Tô nửa trên ĐỎ tươi (0xF800), nửa dưới XANH LÁ (0x07E0)
  writeCmd(p.dc, p.cs, 0x2C);
  digitalWrite(p.dc, HIGH);
  if (p.cs >= 0) digitalWrite(p.cs, LOW);
  for (uint32_t i = 0; i < 240UL * 160UL; i++) {
    SPI.transfer(0xF8); SPI.transfer(0x00);
  }
  yield();
  for (uint32_t i = 0; i < 240UL * 160UL; i++) {
    SPI.transfer(0x07); SPI.transfer(0xE0);
  }
  if (p.cs >= 0) digitalWrite(p.cs, HIGH);

  // Nháy đảo màu 1 nhịp để dễ nhận biết trên mọi tấm nền
  delay(350);
  writeCmd(p.dc, p.cs, 0x21); // Display Inversion ON
  delay(350);
  writeCmd(p.dc, p.cs, 0x20); // Display Inversion OFF

  SPI.endTransaction();
  SPI.end();

  waitOrPause(p);
  pullUpAllSafePins();
}

void setup() {
  Serial.begin(115200);
  pinMode(9, INPUT_PULLUP); // Nút BOOT để giữ lại khi thấy lên màu
  delay(2000);
  Serial.println("=== BAT DAU QUET 32 BO CHAN MIPI-DCS ===");
}

void loop() {
  for (int i = 0; i < profileCount; i++) {
    testUniversalMIPI(profiles[i]);
  }
  Serial.println("--- Het 1 vong M1-M32, lap lai sau 2 giay ---");
  delay(2000);
}
