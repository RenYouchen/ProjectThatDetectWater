from ultralytics import YOLO
model = YOLO("yolo26n-seg.pt")
model.train(data="puddle.v5i.yolo26", imgsz=416, epochs=100)