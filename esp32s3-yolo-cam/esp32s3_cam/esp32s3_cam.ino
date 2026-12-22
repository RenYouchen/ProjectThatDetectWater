// 用網頁或 BOOT 鍵拍照，存到 microSD 卡的 /photos
#include <ESPmDNS.h>
#include <WiFi.h>

#include "capture.h"
#include "web_server.h"
#include "wifi_config.h"

// GPIO 0 是板子上的 BOOT 鍵。外接按鈕時改成其他腳位，另一端接 GND
constexpr int kButtonPin = 0;
constexpr int kLedPin = 48;  // 板載 RGB LED
constexpr uint32_t kHoldMs = 800;           // 按住超過這個時間就開始連拍
constexpr uint32_t kBurstIntervalMs = 500;  // 連拍時每張之間的等待時間
constexpr char kHostname[] = "yolocam";     // http://yolocam.local

void showLed(uint8_t r, uint8_t g, uint8_t b) {
  rgbLedWrite(kLedPin, r, g, b);
}

void halt(const char* message) {
  showLed(40, 0, 0);
  while (true) {
    Serial.println(message);
    delay(3000);
  }
}

// 沒有 Wi-Fi 時 BOOT 鍵仍可拍照，所以不等待連線
void maintainWifi() {
  static bool connected = false;
  static uint32_t lastAttemptMs = 0;
  bool now = WiFi.status() == WL_CONNECTED;
  if (now && !connected) {
    MDNS.end();
    if (MDNS.begin(kHostname)) MDNS.addService("http", "tcp", 80);
    Serial.printf("網頁：http://%s 或 http://%s.local\n", WiFi.localIP().toString().c_str(), kHostname);
  }
  if (!now && (lastAttemptMs == 0 || millis() - lastAttemptMs > 15000)) {
    Serial.printf("連線到 Wi-Fi：%s\n", WIFI_SSID);
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    lastAttemptMs = millis();
  }
  connected = now;
}

bool buttonPressed() {
  if (digitalRead(kButtonPin) == HIGH) return false;
  delay(30);  // 去彈跳
  return digitalRead(kButtonPin) == LOW;
}

// 等待期間持續按住才回傳 true
bool heldFor(uint32_t ms) {
  uint32_t start = millis();
  do {
    if (digitalRead(kButtonPin) == HIGH) return false;
    limitExposure();
    delay(5);
  } while (millis() - start < ms);
  return true;
}

void captureWithLed() {
  showLed(0, 0, 40);  // 藍：處理中
  String result;
  bool saved = captureAndSave(result);
  Serial.println((saved ? "已儲存 " : "失敗：") + result);
  if (saved) showLed(0, 40, 0);  // 綠：成功
  else showLed(40, 0, 0);        // 紅：失敗
}

void setup() {
  Serial.begin(115200);
  pinMode(kButtonPin, INPUT_PULLUP);
  showLed(0, 0, 0);

  if (!psramFound()) halt("找不到 PSRAM，請確認板子型號與 PSRAM 設定");
  if (!startCamera()) halt("相機啟動失敗，請檢查排線與腳位");
  checkCard();

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  if (!startWebServer()) Serial.println("網頁伺服器啟動失敗");
  Serial.println("準備好了，按一下 BOOT 拍一張，按住連拍");
}

void loop() {
  maintainWifi();
  if (!buttonPressed()) {
    limitExposure();
    delay(5);
    return;
  }

  captureWithLed();
  if (heldFor(kHoldMs)) {
    do captureWithLed();
    while (heldFor(kBurstIntervalMs));
  }
  delay(500);
  showLed(0, 0, 0);
}
