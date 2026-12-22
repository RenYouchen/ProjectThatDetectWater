#pragma once

#include <Arduino.h>

#include <memory>
#include <vector>

struct FreeDeleter {
  void operator()(uint8_t* p) const { free(p); }
};

struct Bytes {
  std::unique_ptr<uint8_t, FreeDeleter> data;
  size_t length = 0;
};

bool startCamera();
bool checkCard();
void limitExposure();  // 只能從 loop() 呼叫

// 以下可從任何任務呼叫
bool captureAndSave(String& result);  // 成功時 result 是檔名，失敗時是原因
bool readPreview(Bytes& out);
bool readPhoto(const char* name, Bytes& out);
bool listPhotos(size_t offset, size_t limit, std::vector<String>& names, size_t& total);
