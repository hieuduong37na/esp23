#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold24pt7b.h>

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>

// ===== CẤU HÌNH CHÂN MÀN HÌNH (Sửa nếu bo mạch nối chân khác) =====
#define TFT_SCK   4
#define TFT_MOSI  6
#define TFT_CS    7
#define TFT_DC    3
#define TFT_RST   10
#define TFT_BL    1
#define BTN_DEMO  9   // Nút BOOT có sẵn trên mạch ESP32-C3

// ===== CHUẨN BLE NORDIC UART SERVICE (NUS) =====
#define BLE_DEVICE_NAME "ESP32-C3-HUD"
#define SERVICE_UUID    "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define RX_CHAR_UUID    "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"

// Khởi tạo màn hình
Adafruit_ILI9341 tft = Adafruit_ILI9341(&SPI, TFT_DC, TFT_CS, TFT_RST);

// Biến trạng thái BLE & dữ liệu
portMUX_TYPE dataMux = portMUX_INITIALIZER_UNLOCKED;
char rxBuffer[96] = {0};
volatile bool hasNewData = false;
volatile bool bleConnected = false;
volatile bool needRestartAdv = false;
unsigned long disconnectTime = 0;

// Dữ liệu hiển thị hiện tại
int curSpeed = 0;
int curLimit = 60;
String curAlert = "CHO DU LIEU BLE";

// Lưu trạng thái cũ để chỉ vẽ lại vùng thay đổi (chống nháy màn hình)
int lastSpeed = -1;
int lastLimit = -1;
bool lastOver = false;
bool lastBleState = false;
bool firstDraw = true;
String lastAlert = "";

// Hiệu ứng nhấp nháy khi quá tốc độ
unsigned long lastFlashMs = 0;
bool flashState = false;

// Biến cho nút bấm test Demo
int demoStep = 0;
unsigned long lastBtnMs = 0;

// ===== CALLBACK BLE =====
class HudServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* pServer) override {
    bleConnected = true;
  }
  void onDisconnect(BLEServer* pServer) override {
    bleConnected = false;
    needRestartAdv = true;
    disconnectTime = millis();
  }
};

class HudRxCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* pCharacteristic) override {
    uint8_t* data = pCharacteristic->getData();
    size_t len = pCharacteristic->getLength();
    if (len > 0) {
      portENTER_CRITICAL(&dataMux);
      size_t copyLen = (len < sizeof(rxBuffer) - 1) ? len : (sizeof(rxBuffer) - 1);
      memcpy(rxBuffer, data, copyLen);
      rxBuffer[copyLen] = '\0';
      hasNewData = true;
      portEXIT_CRITICAL(&dataMux);
    }
  }
};

// ===== HÀM HỖ TRỢ CĂN GIỮA CHỮ =====
void drawCenteredText(const String& text, int bx, int by, int bw, int bh,
                      const GFXfont* font, uint8_t size, uint16_t color) {
  tft.setFont(font);
  tft.setTextSize(size);
  tft.setTextColor(color);
  int16_t x1, y1;
  uint16_t w, h;
  tft.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
  int cx = bx + (bw - (int)w) / 2 - x1;
  int cy = by + (bh - (int)h) / 2 - y1;
  tft.setCursor(cx, cy);
  tft.print(text);
}

// ===== CÁC HÀM VẼ GIAO DIỆN HUD =====
void drawTopBar(bool connected) {
  tft.fillRect(0, 0, 320, 28, 0x1082); // Thanh tiêu đề xám đậm
  tft.setFont(NULL);
  tft.setTextSize(2);
  tft.setTextColor(ILI9341_CYAN);
  tft.setCursor(10, 6);
  tft.print("HUD MINI");

  uint16_t dotColor = connected ? ILI9341_GREEN : ILI9341_YELLOW;
  tft.fillCircle(215, 14, 5, dotColor);
  tft.setTextColor(dotColor);
  tft.setCursor(226, 6);
  tft.print(connected ? "BLE OK" : "CHO BLE");
}

void drawSpeedArea(int spd, bool isOver) {
  // Vùng hiển thị tốc độ: x=0..190, y=34..145
  tft.fillRect(0, 34, 190, 112, ILI9341_BLACK);
  uint16_t spdColor = isOver ? ILI9341_RED : ILI9341_WHITE;
  drawCenteredText(String(spd), 0, 38, 190, 100, &FreeSansBold24pt7b, 2, spdColor);

  // Đơn vị km/h
  tft.fillRect(0, 146, 190, 26, ILI9341_BLACK);
  drawCenteredText("km/h", 0, 146, 190, 24, &FreeSansBold12pt7b, 1,
                   isOver ? ILI9341_ORANGE : 0xAD55);
}

void drawSpeedLimitSign(int limit) {
  int cx = 255;
  int cy = 102;
  tft.fillRect(195, 36, 125, 134, ILI9341_BLACK);

  // Vẽ biển báo tròn viền đỏ nền trắng
  tft.fillCircle(cx, cy, 54, ILI9341_RED);
  tft.fillCircle(cx, cy, 42, ILI9341_WHITE);

  String txt = (limit > 0) ? String(limit) : "--";
  drawCenteredText(txt, cx - 42, cy - 42, 84, 84, &FreeSansBold18pt7b, 1, ILI9341_BLACK);
}

void drawAlertBanner(const String& msg, bool isOver, bool flash) {
  uint16_t bgColor = 0x18E3; // Xám xanh mặc định
  uint16_t txtColor = ILI9341_WHITE;
  String displayMsg = msg;

  if (isOver) {
    bgColor = flash ? ILI9341_RED : ILI9341_YELLOW;
    txtColor = flash ? ILI9341_WHITE : ILI9341_BLACK;
    if (displayMsg.length() == 0 || displayMsg == "OK") {
      displayMsg = "QUA TOC DO!";
    }
  } else if (displayMsg.length() > 0 && displayMsg != "OK" && displayMsg != "CHO DU LIEU BLE") {
    bgColor = ILI9341_ORANGE;
    txtColor = ILI9341_BLACK;
  } else if (displayMsg == "OK") {
    bgColor = 0x0320; // Xanh lá đậm
    txtColor = ILI9341_WHITE;
    displayMsg = "TOC DO AN TOAN";
  }

  tft.fillRoundRect(8, 180, 304, 52, 10, bgColor);
  if (displayMsg.length() > 18) {
    // Chữ dài dùng font nhỏ hơn để không tràn khung
    drawCenteredText(displayMsg, 12, 180, 296, 52, NULL, 2, txtColor);
  } else {
    drawCenteredText(displayMsg, 12, 180, 296, 52, &FreeSansBold12pt7b, 1, txtColor);
  }
}

// ===== PHÂN TÍCH GÓI TIN: "TOC_DO,GIOI_HAN,CANH_BAO" =====
// Ví dụ: "68,60,CAM PHAT NGUOI 300M" hoặc "50,60,OK"
void parsePayload(String payload) {
  payload.trim();
  if (payload.length() == 0) return;

  int c1 = payload.indexOf(',');
  if (c1 == -1) {
    curSpeed = payload.toInt();
    return;
  }

  curSpeed = payload.substring(0, c1).toInt();
  int c2 = payload.indexOf(',', c1 + 1);
  if (c2 == -1) {
    curLimit = payload.substring(c1 + 1).toInt();
    curAlert = "OK";
  } else {
    curLimit = payload.substring(c1 + 1, c2).toInt();
    curAlert = payload.substring(c2 + 1);
    curAlert.trim();
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(BTN_DEMO, INPUT_PULLUP);
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH); // Bật đèn nền màn hình

  // Khởi tạo SPI & màn hình 2.4" ở chế độ nằm ngang (320x240)
  SPI.begin(TFT_SCK, -1, TFT_MOSI, TFT_CS);
  tft.begin(40000000);
  tft.setRotation(1); // Đổi thành 3 nếu hình bị lộn ngược 180 độ
  tft.fillScreen(ILI9341_BLACK);

  // Khởi tạo BLE Server
  BLEDevice::init(BLE_DEVICE_NAME);
  BLEDevice::setMTU(128);
  BLEServer* pServer = BLEDevice::createServer();
  pServer->setCallbacks(new HudServerCallbacks());

  BLEService* pService = pServer->createService(SERVICE_UUID);
  BLECharacteristic* pRxChar = pService->createCharacteristic(
    RX_CHAR_UUID,
    BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR
  );
  pRxChar->setCallbacks(new HudRxCallbacks());

  pService->start();
  BLEAdvertising* pAdv = BLEDevice::getAdvertising();
  pAdv->addServiceUUID(SERVICE_UUID);
  pAdv->setScanResponse(true);
  BLEDevice::startAdvertising();

  Serial.println("ESP32-C3 HUD BLE da san sang!");
}

void loop() {
  // 1. Khởi động lại quảng bá BLE sau khi điện thoại ngắt kết nối
  if (needRestartAdv && (millis() - disconnectTime > 300)) {
    needRestartAdv = false;
    BLEDevice::startAdvertising();
  }

  // 2. Xử lý dữ liệu mới nhận từ điện thoại
  if (hasNewData) {
    char localBuf[96];
    portENTER_CRITICAL(&dataMux);
    strncpy(localBuf, rxBuffer, sizeof(localBuf));
    localBuf[sizeof(localBuf) - 1] = '\0';
    hasNewData = false;
    portEXIT_CRITICAL(&dataMux);

    Serial.printf("BLE RX: %s\n", localBuf);
    parsePayload(String(localBuf));
  }

  // 3. Nhấn nút BOOT (GPIO 9) để test giao diện ngay không cần điện thoại
  if (digitalRead(BTN_DEMO) == LOW && (millis() - lastBtnMs > 400)) {
    lastBtnMs = millis();
    demoStep = (demoStep + 1) % 3;
    if (demoStep == 0) parsePayload("48,60,OK");
    if (demoStep == 1) parsePayload("58,60,CAM PHAT NGUOI 300M");
    if (demoStep == 2) parsePayload("72,60,QUA TOC DO! CAM 200M");
  }

  // 4. Cập nhật màn hình (chỉ vẽ lại vùng nào thay đổi)
  bool isOver = (curLimit > 0 && curSpeed > curLimit);

  if (firstDraw || bleConnected != lastBleState) {
    drawTopBar(bleConnected);
    lastBleState = bleConnected;
  }

  if (firstDraw || curSpeed != lastSpeed || isOver != lastOver) {
    drawSpeedArea(curSpeed, isOver);
    lastSpeed = curSpeed;
  }

  if (firstDraw || curLimit != lastLimit) {
    drawSpeedLimitSign(curLimit);
    lastLimit = curLimit;
  }

  if (isOver) {
    if (firstDraw || curAlert != lastAlert || isOver != lastOver || (millis() - lastFlashMs > 450)) {
      lastFlashMs = millis();
      flashState = !flashState;
      drawAlertBanner(curAlert, true, flashState);
      lastAlert = curAlert;
    }
  } else {
    if (firstDraw || curAlert != lastAlert || isOver != lastOver) {
      drawAlertBanner(curAlert, false, false);
      lastAlert = curAlert;
    }
  }

  lastOver = isOver;
  firstDraw = false;
  delay(20);
}
