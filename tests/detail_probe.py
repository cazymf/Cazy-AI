"""Opt-in detector and rig test using local MediaPipe fixtures and an existing replacement job."""
from pathlib import Path
import json
import sys

import cv2
import mediapipe as mp

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "motion-studio"))
from capture import observations
from vision import Detail

root, runtime = map(Path, sys.argv[1:3])
detail = Detail(runtime)
with mp.tasks.vision.PoseLandmarker.create_from_options(mp.tasks.vision.PoseLandmarkerOptions(
        base_options=mp.tasks.BaseOptions(model_asset_path=str(runtime / "pose.task")))) as pose:
    portrait = cv2.imread(str(root / "portrait.jpg"))
    sample = next(observations(pose.detect(detail.image(portrait)), portrait))
    face = detail.measure(portrait, sample, [])["face"]
    assert face["mouthSmileLeft"] > .3
    assert "face" not in detail.measure(portrait, sample, [sample])
hands = []
# The isolated hand images have no body. Supply measured wrist anchors rather
# than claiming a full-body match and exercise the actual hand detector.
for filename, wrist, tip in (("thumb_up.jpg", [.639,.671], [.481,.519]),
                             ("pointing_up.jpg", [.479,.742], [.473,.196])):
    hand = cv2.imread(str(root / filename))
    anchors = [[.1, .1] for _ in range(33)]
    anchors[23] = anchors[24] = [.1, 1.]
    anchors[15], anchors[19] = wrist, tip
    body = {"image": anchors, "world": [[0, 0, 0, int(i == 15)] for i in range(33)]}
    hands.append(detail.measure(hand, body, [])["left"])
    assert "left" not in detail.measure(hand, body, [body])
detail.close()
job = json.loads((root / "job.json").read_text())
job.update(output=str(root / "rig"), render=False)
job["assignments"][0]["model"] = str(root / "rig" / "Coral.glb")
for i, sample in enumerate(job["details"].values()):
    sample.clear()
    sample["left"] = hands[int(i >= 18)]
    if i >= 18:
        sample["face"] = face
(root / "rig" / "job.json").write_text(json.dumps(job))
print("Verified face and two hand detections, rejected duplicate anchors.")
