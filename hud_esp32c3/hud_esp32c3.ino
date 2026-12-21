/*
  Do chan man hinh: thu 120 cach gan 5 chan IO2,3,4,5,7
  vao CLK, SDA, CS, DC, RST. Cach dung se hien chu tren man.
  Nhan giu nut BOOT de dung lai o to hop hien tai.
*/
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>

const int P[5] = {2, 3, 4, 5, 7};

void thu(int clk, int sda, int cs, int dc, int rst, int n) {
  char s[64];
  snprintf(s, sizeof(s), "#%d CLK=%d SDA=%d CS=%d DC=%d RST=%d",
           n, clk, sda, cs, dc, rst);
  Serial.println(s);

  for (int i = 0; i < 5; i++) pinMode(P[i], INPUT);
  SPI.end();
  SPI.begin(clk, -1, sda, -1);

  Adafruit_ST7789 tft(&SPI, cs, dc, rst);
  tft.init(240, 320);
  tft.setSPISpeed(20000000);
  tft.setRotation(1);
  tft.fillScreen(ST77XX_BLUE);
  tft.setTextColor(ST77XX_WHITE);
  tft.setTextSize(3);
  tft.setCursor(10, 20);
  tft.printf("#%d\n\n CLK=%d SDA=%d\n\n CS=%d DC=%d\n\n RST=%d",
             n, clk, sda, cs, dc, rst);
  delay(1500);

  while (digitalRead(9) == LOW) delay(50);   // giu BOOT = tam dung
}

void setup() {
  Serial.begin(115200);
  pinMode(9, INPUT_PULLUP);
  delay(2000);
}

void loop() {
  int n = 0;
  for (int a = 0; a < 5; a++)
  for (int b = 0; b < 5; b++)
  for (int c = 0; c < 5; c++)
  for (int d = 0; d < 5; d++)
  for (int e = 0; e < 5; e++) {
    int m = (1 << a) | (1 << b) | (1 << c) | (1 << d) | (1 << e);
    if (m != 0x1F) continue;               // 5 chan phai khac nhau
    thu(P[a], P[b], P[c], P[d], P[e], ++n);
  }
}
