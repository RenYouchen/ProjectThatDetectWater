# from ultralytics import YOLO
# model = YOLO("yolo26n-seg.pt")
# model.train(data="puddle.v5i.yolo26", imgsz=416, epochs=100)

from ultralytics import YOLO

if __name__ == "__main__":
    model = YOLO("yolo26m-seg.pt")
    model.train(data="puddle.v5i.yolo26", imgsz=416, epochs=100, device=0, batch=32,half=True)
