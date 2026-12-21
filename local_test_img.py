from ultralytics import YOLO

model = YOLO("old/best_m.pt")

model.predict("puddle.v5i.yolo26/valid/images", imgsz=416, conf=0.4, save=True)