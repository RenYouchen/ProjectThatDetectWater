# from ultralytics import YOLO
# model = YOLO("yolo26n-seg.pt")
# model.train(data="puddle.v5i.yolo26", imgsz=416, epochs=100)

# from ultralytics import YOLO
#
# if __name__ == "__main__":
#     model = YOLO("yolo26m-seg.pt")
#     model.train(data="puddle.v5i.yolo26", imgsz=416, epochs=100, device=0, batch=32,half=True)

from ultralytics import YOLO
if __name__ == "__main__":
    model = YOLO("yolo26n.pt")
    model.train(data="combined.yaml", imgsz=416, epochs=60, patience=20, device=0)