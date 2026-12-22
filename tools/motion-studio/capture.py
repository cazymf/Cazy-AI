"""Offline body-pose inference and identification for one reference shot."""
import argparse
import json
import math
from pathlib import Path
import time

import cv2
import mediapipe as mp
import numpy as np
from scipy.optimize import linear_sum_assignment


def associate(tracks, poses, frame, fps):
    active = [t for t in tracks if frame - t["last"] <= fps * 1.25]
    costs = np.full((len(active), len(poses)), 1000.0)
    for i, track in enumerate(active):
        age = frame - track["last"]
        predicted = track["center"] + track["velocity"] * min(age, fps * .35)
        for j, pose in enumerate(poses):
            distance = np.linalg.norm(predicted - pose["center"]) / max(.08, track["size"])
            appearance = cv2.compareHist(track["color"], pose["color"], cv2.HISTCMP_BHATTACHARYYA)
            scale = abs(math.log(pose["size"] / track["size"]))
            if distance < 1.35 and scale < .9:
                costs[i, j] = distance + .7 * appearance + .4 * scale
    rows, columns = linear_sum_assignment(costs)
    return {j: active[i] for i, j in zip(rows, columns) if costs[i, j] < 1.45}


def observations(result, image):
    height, width = image.shape[:2]
    hsv = cv2.cvtColor(image, cv2.COLOR_BGR2HSV)
    for index, (image_pose, world_pose) in enumerate(zip(result.pose_landmarks, result.pose_world_landmarks)):
        points = np.array([[p.x, p.y, p.visibility] for p in image_pose])
        if not np.isfinite(points).all() or min(points[[11, 12, 23, 24], 2]) < .35:
            continue
        world = [[round(p.x, 5), round(p.y, 5), round(p.z, 5), round(p.visibility, 3)]
                 for p in world_pose]
        if not np.isfinite(world).all():
            continue
        xy = points[:, :2]
        torso = xy[[11, 12, 23, 24]]
        size = max(.03, float(np.linalg.norm(torso[:2].mean(0) - torso[2:].mean(0))))
        visible = xy[points[:, 2] > .35]
        if not visible.size:
            continue
        pixels = visible * [width, height]
        crop_min = np.maximum(0, np.floor(pixels.min(0) - 8)).astype(int)
        crop_max = np.minimum([width, height], np.ceil(pixels.max(0) + 8)).astype(int)
        if np.any(crop_max <= crop_min):
            continue
        crop = image[crop_min[1]:crop_max[1], crop_min[0]:crop_max[0]]
        mask = np.zeros((height, width), np.uint8)
        polygon = (torso[[0, 1, 3, 2]].clip(0, 1) * [width - 1, height - 1]).astype(np.int32)
        cv2.fillConvexPoly(mask, polygon, 255)
        hist = cv2.calcHist([hsv], [0, 1, 2], mask, [12, 4, 4], [0, 180, 0, 256, 0, 256])
        cv2.normalize(hist, hist, alpha=1, norm_type=cv2.NORM_L1)
        yield {"index": index, "center": torso[2:].mean(0), "size": size, "color": hist, "crop": crop,
               "image": points[:, :2].round(5).tolist(), "world": world}


def analyze(video, model, output, max_poses, masks=False, full_rate=False):
    cap = cv2.VideoCapture(str(video))
    fps = cap.get(cv2.CAP_PROP_FPS)
    if not cap.isOpened() or not math.isfinite(fps) or fps <= 0:
        raise RuntimeError("Could not decode the reference video.")
    options = mp.tasks.vision.PoseLandmarkerOptions(
        base_options=mp.tasks.BaseOptions(model_asset_path=str(model)),
        running_mode=mp.tasks.vision.RunningMode.VIDEO, num_poses=max_poses, output_segmentation_masks=masks)
    stride = max(1, round(fps / (30 if masks or full_rate else 15)))
    tracks = []
    frame = 0
    last_ms = -1
    max_simultaneous = 0
    started = time.perf_counter()
    first_detection = True
    with mp.tasks.vision.PoseLandmarker.create_from_options(options) as detector:
        while cap.grab():
            frame += 1
            if (frame - 1) % stride:
                continue
            ok, image = cap.retrieve()
            if not ok:
                raise RuntimeError(f"Could not decode frame {frame}.")
            height, width = image.shape[:2]
            if max(height, width) > 1280:
                scale = 1280 / max(height, width)
                image = cv2.resize(image, (round(width * scale), round(height * scale)))
            rgb = cv2.cvtColor(image, cv2.COLOR_BGR2RGB)
            decoded_ms = cap.get(cv2.CAP_PROP_POS_MSEC)
            nominal_ms = round(1000 * (frame - 1) / fps)
            ms = max(last_ms + 1, round(decoded_ms) if decoded_ms > 0 else nominal_ms)
            last_ms = ms
            result = detector.detect_for_video(mp.Image(image_format=mp.ImageFormat.SRGB, data=rgb), ms)
            poses = list(observations(result, image))
            if first_detection and poses:
                print(f"Detected {len(poses)} candidate(s) after {time.perf_counter()-started:.2f}s. Verifying tracks…", flush=True)
                first_detection = False
            max_simultaneous = max(max_simultaneous, len(poses))
            matches = associate(tracks, poses, frame, fps)
            for j, pose in enumerate(poses):
                track = matches.get(j)
                if track is None:
                    track = {"id": len(tracks) + 1, "velocity": np.zeros(2),
                             "samples": [], "color": pose["color"], "thumbnail_written": False}
                    tracks.append(track)
                else:
                    delta = (pose["center"] - track["center"]) / (frame - track["last"])
                    track["velocity"] = .5 * track["velocity"] + .5 * delta
                    track["color"] = .85 * track["color"] + .15 * pose["color"]
                track.update(center=pose["center"], size=pose["size"], last=frame)
                track["samples"].append({"ms": ms, "world": pose["world"], "image": pose["image"]})
                if masks:
                    if not result.segmentation_masks:
                        raise RuntimeError("Pose model returned no segmentation masks.")
                    mask = result.segmentation_masks[pose["index"]].numpy_view()
                    name = f'mask-{track["id"]}-{ms}.png'
                    ok, data = cv2.imencode(".png", (mask > .35).astype(np.uint8) * 255)
                    if not ok:
                        raise RuntimeError("Could not save the performer mask.")
                    (output.parent / name).write_bytes(data.tobytes())
                    track["samples"][-1]["mask"] = name
                if not track["thumbnail_written"]:
                    crop = pose["crop"]
                    scale = min(1, 180 / max(crop.shape[:2]))
                    thumb = cv2.resize(crop, (max(1, round(crop.shape[1] * scale)), max(1, round(crop.shape[0] * scale))))
                    name = f'track-{track["id"]}.jpg'
                    ok, encoded = cv2.imencode(".jpg", thumb)
                    if ok:
                        (output.parent / name).write_bytes(encoded.tobytes())
                        track["thumbnail_written"] = True
                        if track["id"] == 1 and masks:
                            print("CAI_FIRST_PERFORMER", flush=True)
            if frame > 1 and (frame - 1) % (stride * 15) == 0:
                print(f"{len(poses)} in view | Analyzed {ms / 1000:.1f} seconds", flush=True)
    cap.release()
    if frame == 0:
        raise RuntimeError("The reference contained no decodable video frames.")
    usable = [{"id": t["id"], "samples": t["samples"]} for t in tracks if len(t["samples"]) >= 3]
    document = {"schema": 1, "fps": fps / stride, "duration_ms": max(round(frame * 1000 / fps), last_ms + 1),
                "aspect": width / height, "max_simultaneous": max_simultaneous, "tracks": usable}
    output.write_text(json.dumps(document, separators=(",", ":")), encoding="utf-8")
    print(f"{len(usable)} usable tracks in {time.perf_counter() - started:.2f}s", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("video", type=Path)
    parser.add_argument("model", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--max-poses", type=int, default=8)
    parser.add_argument("--masks", action="store_true")
    parser.add_argument("--full-rate", action="store_true")
    args = parser.parse_args()
    if args.max_poses < 1:
        parser.error("--max-poses must be positive")
    analyze(args.video, args.model, args.output, args.max_poses, args.masks, args.full_rate)
