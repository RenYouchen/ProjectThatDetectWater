# ESP32-S3 YOLO 拍照工具

用 ESP32-S3 CAM 收集地板水漬照片，存到 microSD 卡，再整理成 YOLO 物件偵測資料集。

![畫好標註框的照片](docs/labels.jpg)

（為了看清水的邊緣，上圖已加強對比。）

## 功能

- 板子自己提供網頁，可即時預覽、拍照、連拍、瀏覽記憶卡裡的照片
- 實體 BOOT 鍵：按一下拍一張，按住連拍，沒有 Wi-Fi 也能用
- 輸出 640×640，和 YOLO 預設的輸入尺寸相同
- 快門最長約 1/120 秒，減少移動造成的模糊
- 把連續拍攝的照片分成同一組，整理資料集時不會拆到 train 和 val 兩邊

## 資料夾

| 路徑 | 內容 |
|---|---|
| `esp32s3_cam/` | Arduino 韌體 |
| `dataset/photos/` | 36 張照片與 YOLO 標註，類別只有 `water` |
| `dataset/make-dataset.mjs` | 檢查標註，分成 train 和 val，產生 `data.yaml` |

## 需要的東西

- ESP32-S3 CAM，有 8MB OPI PSRAM（例如 N16R8）。腳位以 Freenove ESP32-S3 WROOM CAM 與相容板為準
- FAT32 格式的 microSD 卡
- 2.4GHz Wi-Fi（只有使用網頁時需要）
- [arduino-cli](https://arduino.github.io/arduino-cli/) 與 `esp32:esp32` core（以 3.1.1 編譯過），不需要其他函式庫
- Node.js 20.11 以上（整理資料集用）

## 燒錄

以下指令都在這個資料夾執行。

1. 複製設定檔，填入 Wi-Fi 名稱和密碼。`wifi_config.h` 不會進 git。

   ```bash
   cp esp32s3_cam/wifi_config.example.h esp32s3_cam/wifi_config.h
   ```

2. 查出連接埠，把 `<port>` 換成查到的值後燒錄。

   ```bash
   arduino-cli board list
   arduino-cli compile --upload -p <port> esp32s3_cam
   ```

3. 打開序列埠訊息，按一下板子上的 RST，就會看到網頁網址。

   ```bash
   arduino-cli monitor -p <port> -c baudrate=115200
   ```

燒錄時連不上板子的話，按住 BOOT，按一下 RST，再放開 BOOT，然後重試。

## 拍照

用同一個 Wi-Fi 的裝置打開序列埠顯示的網址，或 `http://yolocam.local`。

LED 顏色只對應 BOOT 鍵拍照：藍色是處理中，綠色是已存好，紅色是失敗。

照片存在記憶卡的 `/photos/`，檔名是 `g<組號>_<序號>.jpg`。間隔 10 秒內的照片算同一組，換場景時請等 10 秒以上再拍。

> 網頁沒有密碼，同一個 Wi-Fi 的人都能看到畫面和照片，請不要在公用 Wi-Fi 使用。

## 標註與訓練

1. 把照片複製到 `dataset/photos/`，用標註工具（例如 Label Studio 或 labelImg）畫框，匯出 YOLO 格式。`.txt` 要和照片同名，沒有水的照片放空白的 `.txt`。
2. 整理資料集，完成後會印出 `data.yaml` 的路徑。

   ```bash
   node dataset/make-dataset.mjs
   ```

3. 安裝 [Ultralytics](https://docs.ultralytics.com/) 後訓練：

   ```bash
   yolo detect train data=<data.yaml 路徑> model=yolo11n.pt imgsz=640 epochs=100
   ```

標註是方框，只能訓練偵測模型，不能直接用來訓練分割模型（檔名有 `-seg` 的模型）。

## 目前的照片

- 標註由 AI 看圖產生，**尚未經過人工複查**。水膜很薄的照片，邊界是推估的
- 多數照片來自同一種灰色地板，只有 1 張沒有水，還不足以訓練出可靠的模型。接下來最需要不同的地板，以及有燈光反射的乾地板
- 部分檔名經過調整，讓拍同一處的照片屬於同一組

## 常用設定

| 檔案 | 名稱 | 用途 |
|---|---|---|
| `esp32s3_cam.ino` | `kButtonPin` | 拍照按鈕腳位，外接按鈕的另一端接 GND |
| `capture.cpp` | `kMaxExposureUs` | 快門上限。越短越不會模糊，但照片越暗 |
| `capture.cpp` | `kFlipVertical`、`kMirror` | 畫面上下、左右翻轉 |
| `capture.cpp` | `kSdClkPin`、`kSdCmdPin`、`kSdDataPin` | microSD 卡腳位 |
