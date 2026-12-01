import time, cv2, numpy as np, requests
from ultralytics import YOLO

IP = "172.20.10.3"            # 改成你的 ESP32-CAM IP
model = YOLO("yolov8n-seg.pt")  # 階段四完成後換成 best.pt

while True:
    try:
        img = requests.get(f"http://{IP}/capture", timeout=1).content
        frame = cv2.imdecode(np.frombuffer(img, np.uint8), cv2.IMREAD_COLOR)
    except Exception as e:
        print("取圖失敗：", e)
        time.sleep(5)
        continue

    r = model(frame, conf=0.4, verbose=False)[0]
    cv2.imshow("result", r.plot())
    cv2.waitKey(1)
    time.sleep(5)