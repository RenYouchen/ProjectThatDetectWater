import time, cv2, numpy as np, requests
from ultralytics import YOLO
# https://steam.oxxostudio.tw/category/python/ai/opencv-read-video.html
IP = "172.20.10.3"
# STREAM = f"http://{IP}:81/stream"
# model = YOLO("yolov8n-seg.pt")
model = YOLO("old/best_m.pt")
STREAM = 0
cap = cv2.VideoCapture(STREAM)

if not cap.isOpened():
    print("Failed to open camera")
    exit()
while True:
    ret, frame = cap.read()
    if not ret:
        print("Failed to capture frame")
        cap = cv2.VideoCapture(STREAM)
        continue
    r = model(frame)[0]
    cv2.imshow("frame", r.plot())
    if cv2.waitKey(1) == ord('q'):  # 每一毫秒更新一次，直到按下 q 結束
        break
cap.release()
cv2.destroyAllWindows()