// Danh sách các chân GPIO an toàn trên ESP32-C3
const int testPins[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 20, 21};
const int pinCount = sizeof(testPins) / sizeof(testPins[0]);

void setup() {
  Serial.begin(115200);
  delay(2000);
  Serial.println("=== BAT DAU DO CHAN DEN NEN (TFT_BL) ===");
}

void loop() {
  for (int i = 0; i < pinCount; i++) {
    int pin = testPins[i];
    pinMode(pin, OUTPUT);

    Serial.printf("Dang thu GPIO %d -> HIGH (muc cao)\n", pin);
    digitalWrite(pin, HIGH);
    delay(1500);

    Serial.printf("Dang thu GPIO %d -> LOW  (muc thap)\n", pin);
    digitalWrite(pin, LOW);
    delay(1500);

    pinMode(pin, INPUT); // Trả chân về trạng thái trung tính trước khi đổi chân
  }
  Serial.println("--- Xong 1 vong, lap lai sau 2 giay ---");
  delay(2000);
}
