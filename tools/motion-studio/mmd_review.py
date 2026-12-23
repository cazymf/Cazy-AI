"""Review anime pose candidates on a selected range without inferring depth."""
import json
from pathlib import Path
import sys

import cv2
import numpy as np

BODY = ((5,6),(5,7),(7,9),(6,8),(8,10),(5,11),(6,12),(11,12),
        (11,13),(13,15),(12,14),(14,16))


def review(root, job, report):
    pack = Path(job["runtime"]) / "anime-review"
    models = sorted((pack / "models").glob("*.onnx"))
    performance = job.get("reviewModel") == "performance"
    det_prefix = "yolox_m_" if performance else "yolox_tiny_"
    pose_prefix = "rtmw-dw-x-l_" if performance else "rtmw-dw-l-m_"
    det_size, pose_size = ((640, 640), (288, 384)) if performance else ((416, 416), (192, 256))
    detector = next((p for p in models if p.name.startswith(det_prefix)), None)
    estimator = next((p for p in models if p.name.startswith(pose_prefix)), None)
    if not detector or not estimator or not (pack / "packages" / "rtmlib").is_dir():
        raise RuntimeError("Install the optional RTMW review pack in the local Motion Studio runtime.")
    sys.path.insert(0, str(pack / "packages"))
    from rtmlib import Wholebody
    model = Wholebody(det=str(detector), det_input_size=det_size,
                      pose=str(estimator), pose_input_size=pose_size, device="cpu")
    video = cv2.VideoCapture(job["reference"])
    try:
        rate = video.get(cv2.CAP_PROP_FPS)
        total = int(video.get(cv2.CAP_PROP_FRAME_COUNT))
        if not video.isOpened() or not np.isfinite(rate) or rate <= 0 or total <= 0:
            raise RuntimeError("The reference video could not be opened.")
        first = max(0, round(float(job.get("reviewStart", 0)) * rate))
        seconds = max(.1, min(20, float(job.get("reviewLength", 4))))
        stop = min(total, first + max(1, round(seconds * rate)))
        frames = sorted(set(np.linspace(first, stop-1, min(24, stop-first)).round().astype(int))) if stop > first else []
        if not frames:
            raise ValueError("The review starts after the end of the reference.")
        tiles, records = [], []
        for i, frame in enumerate(frames):
            if (root / "cancel").exists():
                raise InterruptedError("Pose review cancelled.")
            video.set(cv2.CAP_PROP_POS_FRAMES, int(frame))
            ok, image = video.read()
            if not ok:
                raise RuntimeError(f"Could not decode frame {frame}.")
            coords, scores = model(image)
            valid = 0
            for points, conf in zip(coords, scores):
                good = int((conf[5:17] >= .4).sum()) >= 8
                valid += int(good)
                color = (100,225,110) if good else (55,165,255)
                for a,b in BODY:
                    if min(conf[a],conf[b]) >= .4:
                        cv2.line(image, tuple(points[a].round().astype(int)),
                                 tuple(points[b].round().astype(int)), color, 3, cv2.LINE_AA)
            records.append({"frame": int(frame), "seconds": frame/rate,
                            "bodyCandidates": valid, "keypoints": np.asarray(coords).tolist(),
                            "scores": np.asarray(scores).tolist()})
            canvas = np.full((172, 240, 3), 24, np.uint8)
            height,width = image.shape[:2]
            scale = min(240/width, 142/height)
            size = max(1,round(width*scale)),max(1,round(height*scale))
            x,y = (240-size[0])//2,(142-size[1])//2
            canvas[y:y+size[1],x:x+size[0]] = cv2.resize(image,size,interpolation=cv2.INTER_AREA)
            cv2.putText(canvas, f"{frame/rate:.2f}s | {valid} bodies", (9,162),
                        cv2.FONT_HERSHEY_SIMPLEX,.45,(238,238,238),1,cv2.LINE_AA)
            tiles.append(canvas)
            report(8+int(88*(i+1)/len(frames)),f"Reviewed {i+1} of {len(frames)} frames")
        while len(tiles)%4:
            tiles.append(np.full_like(tiles[0],24))
        sheet=np.vstack([np.hstack(tiles[i:i+4]) for i in range(0,len(tiles),4)])
        path=root/"Pose Review.png"
        encoded,buffer=cv2.imencode(".png",sheet)
        if not encoded:
            raise RuntimeError("Could not encode the review sheet.")
        path.write_bytes(buffer.tobytes())
        (root/"Pose Review.json").write_text(json.dumps(records,allow_nan=False),encoding="utf-8")
        hits=sum(bool(r["bodyCandidates"]) for r in records)
        report(100,f"Body candidates passed the score threshold on {hits} of {len(records)} samples", review=str(path))
    finally:
        video.release()
