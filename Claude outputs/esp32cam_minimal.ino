// ESP32-CAM 精簡版：/capture 拍照、/stream 串流、/alert 接收辨識結果
// 開發板：AI Thinker ESP32-CAM，PSRAM 設為 Enabled

#include "esp_camera.h"
#include "esp_http_server.h"
#include "esp_wifi.h"
#include <WiFi.h>

// ===== 改成你的 Wi-Fi =====
const char *WIFI_SSID = "你的WiFi名稱";
const char *WIFI_PASS = "你的WiFi密碼";

// ===== 警示輸出腳位 =====
#define LED_PIN   33  // 板載紅色小燈，低電位亮
#define ALERT_PIN 14  // 外接蜂鳴器或繼電器模組（與 SD 卡共用，用了就不能插 SD 卡）

// ===== AI Thinker 相機腳位 =====
#define PWDN_GPIO_NUM  32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM   0
#define SIOD_GPIO_NUM  26
#define SIOC_GPIO_NUM  27
#define Y9_GPIO_NUM    35
#define Y8_GPIO_NUM    34
#define Y7_GPIO_NUM    39
#define Y6_GPIO_NUM    36
#define Y5_GPIO_NUM    21
#define Y4_GPIO_NUM    19
#define Y3_GPIO_NUM    18
#define Y2_GPIO_NUM     5
#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM  23
#define PCLK_GPIO_NUM  22

// ---------- 相機初始化 ----------
bool initCamera() {
  camera_config_t config = {};
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;

  config.xclk_freq_hz = 20000000;
  config.ledc_timer = LEDC_TIMER_0;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = FRAMESIZE_VGA;   // 640x480
  config.jpeg_quality = 12;            // 10–20，數字越大檔案越小
  config.fb_count = 2;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.grab_mode = CAMERA_GRAB_LATEST;  // 永遠拿最新的畫面

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("相機初始化失敗：0x%x\n", err);
    return false;
  }
  return true;
}

// ---------- /capture：回傳一張 JPEG ----------
static esp_err_t capture_handler(httpd_req_t *req) {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }
  httpd_resp_set_type(req, "image/jpeg");
  esp_err_t res = httpd_resp_send(req, (const char *)fb->buf, fb->len);
  esp_camera_fb_return(fb);
  return res;
}

// ---------- /stream：MJPEG 串流 ----------
#define BOUNDARY "frame"
static esp_err_t stream_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=" BOUNDARY);
  char header[128];

  while (true) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) return ESP_FAIL;

    int len = snprintf(header, sizeof(header),
                       "\r\n--" BOUNDARY "\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                       (unsigned)fb->len);
    esp_err_t res = httpd_resp_send_chunk(req, header, len);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
    esp_camera_fb_return(fb);

    if (res != ESP_OK) break;  // 用戶端關閉連線
  }
  return ESP_OK;
}

// ---------- /alert?on=1 或 0：接收電腦的辨識結果 ----------
static esp_err_t alert_handler(httpd_req_t *req) {
  char query[32], val[8];
  int on = 0;
  if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
      httpd_query_key_value(query, "on", val, sizeof(val)) == ESP_OK) {
    on = atoi(val);
  }
  digitalWrite(LED_PIN, on ? LOW : HIGH);
  digitalWrite(ALERT_PIN, on ? HIGH : LOW);
  return httpd_resp_sendstr(req, on ? "ON" : "OFF");
}

// ---------- 啟動兩個伺服器 ----------
// 串流會一直佔住伺服器，所以放在獨立的 port 81，
// 這樣串流進行時 /capture 和 /alert 仍然能回應
void startServers() {
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();

  httpd_handle_t main_server = NULL;
  if (httpd_start(&main_server, &cfg) == ESP_OK) {
    httpd_uri_t capture_uri = {};
    capture_uri.uri = "/capture";
    capture_uri.method = HTTP_GET;
    capture_uri.handler = capture_handler;
    httpd_register_uri_handler(main_server, &capture_uri);

    httpd_uri_t alert_uri = {};
    alert_uri.uri = "/alert";
    alert_uri.method = HTTP_GET;
    alert_uri.handler = alert_handler;
    httpd_register_uri_handler(main_server, &alert_uri);
  }

  cfg.server_port = 81;
  cfg.ctrl_port += 1;  // 每個伺服器的控制埠必須不同
  httpd_handle_t stream_server = NULL;
  if (httpd_start(&stream_server, &cfg) == ESP_OK) {
    httpd_uri_t stream_uri = {};
    stream_uri.uri = "/stream";
    stream_uri.method = HTTP_GET;
    stream_uri.handler = stream_handler;
    httpd_register_uri_handler(stream_server, &stream_uri);
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);  // 開機先關燈
  pinMode(ALERT_PIN, OUTPUT);
  digitalWrite(ALERT_PIN, LOW);

  if (!initCamera()) {
    delay(3000);
    ESP.restart();  // 初始化失敗就重開機再試
  }

  WiFi.begin(WIFI_SSID, WIFI_PASS);
  WiFi.setSleep(false);
  Serial.print("連線 Wi-Fi 中");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  esp_wifi_set_ps(WIFI_PS_NONE);  // 關閉省電，降低延遲

  startServers();
  String ip = WiFi.localIP().toString();
  Serial.println("\n連線成功");
  Serial.println("拍照：http://" + ip + "/capture");
  Serial.println("串流：http://" + ip + ":81/stream");
  Serial.println("警示：http://" + ip + "/alert?on=1");
}

void loop() {
  // Wi-Fi 斷線時自動重連
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.reconnect();
  }
  delay(5000);
}
