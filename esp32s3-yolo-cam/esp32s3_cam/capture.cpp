// 拍照、曝光控制與 microSD 卡
#include "capture.h"

#include <Preferences.h>
#include <SD_MMC.h>
#include <dirent.h>

#include <algorithm>
#include <mutex>
#include <vector>

#include "esp_camera.h"

namespace {

// 間隔不超過這個時間的照片算同一組，整理資料集時不會被拆到 train 和 val 兩邊
constexpr uint32_t kGroupGapMs = 10000;
// 曝光時間上限，越短越不會因為移動而模糊，但照片越暗、雜訊越多。
// 1/120 秒剛好配合 60Hz 市電的燈光閃爍，再短的話室內可能出現橫條紋
constexpr uint32_t kMaxExposureUs = 8333;
constexpr int kSdClkPin = 39;
constexpr int kSdCmdPin = 38;
constexpr int kSdDataPin = 40;
constexpr int kImageSize = 640;  // 輸出邊長，和 YOLO 預設的 imgsz 相同，必須是 4 的倍數
constexpr bool kFlipVertical = false;
constexpr bool kMirror = false;

// 按鈕（loop）和網頁（HTTP 任務）會同時使用相機與卡片
std::mutex deviceMutex;

// 腳位適用 Freenove ESP32-S3 WROOM CAM 與相容板（和 ESP32-S3-EYE 相同）
camera_config_t cameraConfig() {
  camera_config_t c = {};
  c.pin_pwdn = -1;
  c.pin_reset = -1;
  c.pin_xclk = 15;
  c.pin_sccb_sda = 4;
  c.pin_sccb_scl = 5;
  c.pin_d0 = 11;
  c.pin_d1 = 9;
  c.pin_d2 = 8;
  c.pin_d3 = 10;
  c.pin_d4 = 12;
  c.pin_d5 = 18;
  c.pin_d6 = 17;
  c.pin_d7 = 16;
  c.pin_vsync = 6;
  c.pin_href = 7;
  c.pin_pclk = 13;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer = LEDC_TIMER_0;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_UXGA;  // 只決定緩衝區大小，實際輸出由 setSquareOutput() 設定
  c.jpeg_quality = 10;            // 數字越小畫質越好、檔案越大
  c.fb_count = 2;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;
  return c;
}

bool isOv3660Family(const sensor_t* s) {
  return s->id.PID == OV3660_PID || s->id.PID == OV5640_PID;
}

// 驅動沒有 640x640 選項，所以取畫面中央的正方形再縮小
bool setSquareOutput() {
  sensor_t* s = esp_camera_sensor_get();
  if (s->id.PID == OV2640_PID) {
    // 第一個參數 0 是 UXGA 模式：1600x1200 中央的 1200x1200
    return s->set_res_raw(s, 0, 0, 0, 0, 200, 0, 1200, 1200, kImageSize, kImageSize, true, false) == 0;
  }
  if (isOv3660Family(s)) {
    // 先套用驅動內建的正方形裁切，再改輸出尺寸
    return s->set_framesize(s, FRAMESIZE_240X240) == 0
        && s->set_reg(s, 0x3808, 0xFFFF, kImageSize) >= 0
        && s->set_reg(s, 0x380A, 0xFFFF, kImageSize) >= 0;
  }
  return false;
}

int exposureLines = 0;  // 曝光上限換算成感光元件的掃描行數

uint32_t measureFrameUs() {
  uint32_t shortest = UINT32_MAX;
  int64_t previous = 0;
  for (int i = 0; i < 12; i++) {
    camera_fb_t* frame = esp_camera_fb_get();
    if (!frame) continue;
    int64_t now = frame->timestamp.tv_sec * 1000000LL + frame->timestamp.tv_usec;
    esp_camera_fb_return(frame);
    // 中間可能漏掉畫面，所以取最短的間隔
    if (previous && now > previous) shortest = min(shortest, (uint32_t)(now - previous));
    previous = now;
  }
  return shortest;
}

void setupExposure() {
  sensor_t* s = esp_camera_sensor_get();
  bool ov2640 = s->id.PID == OV2640_PID;
  if (!ov2640 && !isOv3660Family(s)) {
    Serial.printf("不支援限制這個感光元件的曝光：0x%x\n", s->id.PID);
    return;
  }

  uint32_t frameUs = measureFrameUs();
  int frameLines = ov2640 ? 1248 : s->get_reg(s, 0x380E, 0xFFFF);
  if (frameUs == UINT32_MAX || frameLines <= 0) {
    Serial.println("無法測量畫面時間，曝光維持自動");
    return;
  }
  exposureLines = constrain((int)((uint64_t)frameLines * kMaxExposureUs / frameUs), 1, frameLines);

  if (ov2640) {
    s->set_gainceiling(s, GAINCEILING_32X);
  } else {
    // 這兩款的自動曝光本來就能設上限（60Hz、50Hz 各一組）
    s->set_reg(s, 0x3A02, 0xFFFF, exposureLines);
    s->set_reg(s, 0x3A14, 0xFFFF, exposureLines);
    s->set_reg(s, 0x3A18, 0x3FF, 0x1F0);  // 增益上限約 31 倍
  }
  Serial.printf("感光元件 0x%x，每張 %u us，曝光上限 %d 行\n", s->id.PID, (unsigned)frameUs, exposureLines);
}

bool cardReady = false;

bool mountCard() {
  if (cardReady) return true;
  SD_MMC.setPins(kSdClkPin, kSdCmdPin, kSdDataPin);
  if (!SD_MMC.begin("/sdcard", true)) {  // true：只用一條資料線
    Serial.println("讀不到 microSD 卡，請確認已插好且為 FAT32 格式");
    return false;
  }
  if (!SD_MMC.exists("/photos") && !SD_MMC.mkdir("/photos")) {
    Serial.println("無法在卡片建立 /photos");
    SD_MMC.end();
    return false;
  }
  cardReady = true;
  Serial.printf("microSD 卡剩餘 %llu MB\n", (SD_MMC.totalBytes() - SD_MMC.usedBytes()) / (1024 * 1024));
  return true;
}

void unmountCard() {
  SD_MMC.end();
  cardReady = false;
}

String photoName(uint32_t group, uint32_t index) {
  char name[32];
  snprintf(name, sizeof(name), "g%05u_%04u.jpg", (unsigned)group, (unsigned)index);
  return name;
}

String photoPath(const String& name) {
  return "/photos/" + name;
}

bool parsePhotoName(const char* name, unsigned& group, unsigned& index) {
  int length = 0;
  return sscanf(name, "g%5u_%4u.jpg%n", &group, &index, &length) == 2 && length == 15 && name[length] == '\0';
}

// 板子沒有時鐘，所以用編號命名。組號存在板子裡，清空卡片後也不會重複
uint32_t nextGroup() {
  Preferences prefs;
  prefs.begin("camera");
  uint32_t group = prefs.getUInt("group", 0) + 1;
  while (SD_MMC.exists(photoPath(photoName(group, 1)))) group++;
  prefs.putUInt("group", group);
  prefs.end();
  return group;
}

String nextPhotoName() {
  static uint32_t group = 0;
  static uint32_t index = 0;
  static uint32_t lastShotMs = 0;
  if (group == 0 || millis() - lastShotMs > kGroupGapMs) {
    group = nextGroup();
    index = 0;
  }
  lastShotMs = millis();
  return photoName(group, ++index);
}

camera_fb_t* takePhoto() {
  // 緩衝區裡可能是按下按鈕前的畫面，丟掉一張再拍
  camera_fb_t* stale = esp_camera_fb_get();
  if (stale) esp_camera_fb_return(stale);
  return esp_camera_fb_get();
}

bool copyBytes(const uint8_t* data, size_t length, Bytes& out) {
  out.data.reset(static_cast<uint8_t*>(ps_malloc(length)));
  if (!out.data) return false;
  memcpy(out.data.get(), data, length);
  out.length = length;
  return true;
}

bool savePhoto(const camera_fb_t* photo, String& result) {
  String name = nextPhotoName();
  String path = photoPath(name);
  File file = SD_MMC.open(path, FILE_WRITE);
  size_t written = file ? file.write(photo->buf, photo->len) : 0;
  if (file) file.close();
  if (written != photo->len) {
    SD_MMC.remove(path);
    unmountCard();  // 下次使用時重新掛載
    result = "寫入失敗，卡片可能已滿或被拔出";
    return false;
  }
  result = name;
  return true;
}

}  // namespace

bool startCamera() {
  camera_config_t config = cameraConfig();
  esp_err_t error = esp_camera_init(&config);
  if (error != ESP_OK) {
    Serial.printf("相機錯誤碼：0x%x\n", error);
    return false;
  }
  if (!setSquareOutput()) {
    Serial.printf("無法設定 %dx%d 輸出\n", kImageSize, kImageSize);
    return false;
  }
  sensor_t* sensor = esp_camera_sensor_get();
  sensor->set_vflip(sensor, kFlipVertical);
  sensor->set_hmirror(sensor, kMirror);
  setupExposure();
  return true;
}

// OV2640 的自動曝光不能設上限：超過上限時固定曝光、只調增益；夠亮時再交回自動
void limitExposure() {
  static bool limited = false;
  static uint32_t lastCheckMs = 0;
  sensor_t* s = esp_camera_sensor_get();
  if (exposureLines == 0 || s->id.PID != OV2640_PID || millis() - lastCheckMs < 200) return;
  lastCheckMs = millis();

  if (limited) {
    int gain = s->get_reg(s, 0x100, 0xFF);
    if (gain == 0) {  // 增益已經最低，代表畫面夠亮
      s->set_exposure_ctrl(s, 1);
      limited = false;
    }
    return;
  }
  int high = s->get_reg(s, 0x145, 0x3F);
  int middle = s->get_reg(s, 0x110, 0xFF);
  int low = s->get_reg(s, 0x104, 0x03);
  if (high < 0 || middle < 0 || low < 0) return;
  if (((high << 10) | (middle << 2) | low) > exposureLines) {
    s->set_exposure_ctrl(s, 0);
    s->set_aec_value(s, exposureLines);
    limited = true;
  }
}

bool checkCard() {
  std::lock_guard<std::mutex> lock(deviceMutex);
  return mountCard();
}

bool captureAndSave(String& result) {
  std::lock_guard<std::mutex> lock(deviceMutex);
  if (!mountCard()) {
    result = "讀不到 microSD 卡";
    return false;
  }
  camera_fb_t* photo = takePhoto();
  if (!photo) {
    result = "拍照失敗";
    return false;
  }
  bool saved = savePhoto(photo, result);
  esp_camera_fb_return(photo);
  return saved;
}

bool readPreview(Bytes& out) {
  std::lock_guard<std::mutex> lock(deviceMutex);
  camera_fb_t* frame = esp_camera_fb_get();
  if (!frame) return false;
  bool copied = copyBytes(frame->buf, frame->len, out);
  esp_camera_fb_return(frame);
  return copied;
}

bool readPhoto(const char* name, Bytes& out) {
  unsigned group, index;
  if (!parsePhotoName(name, group, index)) return false;

  std::lock_guard<std::mutex> lock(deviceMutex);
  if (!mountCard()) return false;
  File file = SD_MMC.open(photoPath(name));
  if (!file) return false;
  size_t length = file.size();
  out.data.reset(static_cast<uint8_t*>(ps_malloc(length)));
  out.length = length;
  bool complete = length > 0 && out.data && file.read(out.data.get(), length) == length;
  file.close();
  return complete;
}

bool listPhotos(size_t offset, size_t limit, std::vector<String>& names, size_t& total) {
  std::lock_guard<std::mutex> lock(deviceMutex);
  if (!mountCard()) return false;
  DIR* dir = opendir("/sdcard/photos");
  if (!dir) {
    unmountCard();
    return false;
  }
  std::vector<std::pair<unsigned, unsigned>> photos;
  while (dirent* entry = readdir(dir)) {
    unsigned group, index;
    if (parsePhotoName(entry->d_name, group, index)) photos.emplace_back(group, index);
  }
  closedir(dir);

  std::sort(photos.rbegin(), photos.rend());  // 新的在前
  total = photos.size();
  for (size_t i = offset; i < total && names.size() < limit; i++) {
    names.push_back(photoName(photos[i].first, photos[i].second));
  }
  return true;
}
