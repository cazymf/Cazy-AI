"""Write editable standard Japanese MMD bone and morph channels from CAI capture data."""
import json
from pathlib import Path
import struct

import numpy as np
from scipy.ndimage import gaussian_filter1d
from scipy.spatial.transform import Rotation


def unit(vectors, fallback):
    lengths = np.linalg.norm(vectors, axis=-1, keepdims=True)
    return np.where(lengths > 1e-6, vectors / np.maximum(lengths, 1e-6), fallback)


def orientation(across, up):
    y = unit(up, [0., 1., 0.])
    x = unit(across - (across * y).sum(axis=1, keepdims=True) * y, [1., 0., 0.])
    perpendicular = np.cross(np.eye(3)[np.argmin(abs(y), axis=1)], y)
    z = unit(np.cross(x, y), unit(perpendicular, [0., 0., 1.]))
    return Rotation.from_matrix(np.stack((np.cross(y, z), y, z), axis=2))


def swing(rest, target):
    """Shortest turn from a rest vector, with a stable axis near 180 degrees."""
    rest = np.asarray(rest) / np.linalg.norm(rest)
    target = unit(target, rest)
    q = np.column_stack((np.cross(rest, target), 1 + target @ rest))
    axis = np.cross(rest, np.eye(3)[np.argmin(abs(rest))])
    return Rotation.from_quat(unit(q, np.r_[axis / np.linalg.norm(axis), 0.]))


def detail_capture(options, samples, tracks, selected):
    if "details" in options:
        return options["details"]
    if not options.get("video") or not options.get("runtime"):
        return {}
    import cv2
    from vision import Detail
    root = Path(options["runtime"])
    if not all((root / name).is_file() for name in ("face.task", "hand.task")):
        print("Face and hand models missing. Run 3D Studio setup for detail capture.", flush=True)
        return {}
    rivals = {}
    chosen = {s["ms"]: identity for s, identity in zip(samples, selected)}
    for track in tracks:
        for sample in track["samples"]:
            if track["id"] != chosen.get(sample["ms"]):
                rivals.setdefault(sample["ms"], []).append(sample)
    detail = Detail(root)
    video = cv2.VideoCapture(str(options["video"]))
    try:
        if not video.isOpened():
            raise ValueError("Cannot open original video for face and hand tracking.")
        result = {}
        index = -1
        fps = video.get(cv2.CAP_PROP_FPS) or 30.
        for sample in samples:
            ms = sample["ms"]
            while index < 0 or max(video.get(cv2.CAP_PROP_POS_MSEC), index * 1000 / fps) < ms - 500 / fps:
                if not video.grab():
                    return result
                index += 1
            ok, frame = video.retrieve()
            if ok:
                result[str(ms)] = detail.measure(frame, sample, rivals.get(ms, []))
        return result
    finally:
        video.release()
        detail.close()


def resample(times, values, clock, smooth):
    values = np.asarray(values)
    flat = values.reshape(len(times), -1)
    rows = np.stack([np.interp(clock, times, column) for column in flat.T], axis=1)
    if smooth > 0:
        rows = gaussian_filter1d(rows, smooth * 2.4, axis=0, mode="nearest")
    return rows.reshape((len(clock), *values.shape[1:]))


def lock_contacts(ankle, visible):
    """Hold contiguous, slow ground contacts and release on lift or lost visibility."""
    speed = np.linalg.norm(np.gradient(ankle, axis=0), axis=1)
    contact = (ankle[:, 1] < .42) & (speed < .29) & visible
    edges = np.flatnonzero(np.diff(np.r_[False, contact, False]))
    count = 0
    for start, end in edges.reshape(-1, 2):
        if end - start < 3:
            continue
        anchor = np.median(ankle[start:end], axis=0)
        anchor[1] = 0.
        ankle[start:end] = anchor
        count += 1
    return count


def body_channels(points, image, seen, feet):
    # MMD axes are right, up and away from camera. Standard leg length ~10 MMD units.
    hips = (points[:, 23] + points[:, 24]) / 2
    shoulders = (points[:, 11] + points[:, 12]) / 2
    torso = orientation(points[:, 11] - points[:, 12], shoulders - hips)
    pelvis = orientation(points[:, 23] - points[:, 24], shoulders - hips)
    head = orientation(points[:, 7] - points[:, 8], (points[:, 7] + points[:, 8]) / 2 - shoulders)
    face = torso.inv() * head
    head_angle = face.as_rotvec()
    head_angle[~seen[:, [7, 8]].all(axis=1)] = 0.
    rotations = {"上半身": torso, "下半身": pelvis,
                 "頭": Rotation.from_rotvec(np.clip(head_angle, -.85, .85))}
    positions = {}
    hip_image = (image[:, 23] + image[:, 24]) / 2
    shoulder_image = (image[:, 11] + image[:, 12]) / 2
    scale = np.maximum(.05, np.linalg.norm(shoulder_image - hip_image, axis=1))
    root = np.zeros_like(hips)
    root[:, 0] = np.clip((hip_image[:, 0] - hip_image[0, 0]) * 4.8 / np.median(scale), -40, 40)
    root[:, 2] = np.clip((np.median(scale) / scale - 1) * 8., -6, 8)
    ankles = []
    count = 0
    for i, label in enumerate(("左", "右")):
        sign = 1 if not i else -1
        rest = (sign, -.75, 0)
        arm = swing(rest, points[:, 13+i] - points[:, 11+i])
        forearm = swing(rest, points[:, 15+i] - points[:, 13+i])
        rotations[label+"腕"] = torso.inv() * arm
        rotations[label+"ひじ"] = arm.inv() * forearm
        palm = .5 * (points[:, 17+i] + points[:, 19+i]) - points[:, 15+i]
        wrist_angle = (forearm.inv() * swing(rest, palm)).as_rotvec()
        rotations[label+"手首"] = Rotation.from_rotvec(np.clip(wrist_angle, -.66, .66))
        thigh = points[:, 25+i] - points[:, 23+i]
        shin = points[:, 27+i] - points[:, 25+i]
        upper = swing([0., -1., 0.], thigh)
        lower = swing([0., -1., 0.], shin)
        rotations[label+"足"] = pelvis.inv() * upper
        rotations[label+"ひざ"] = upper.inv() * lower
        rotations[label+"足首"] = lower.inv()
        ankle = (pelvis.apply([.9*sign, 0., 0.]) + upper.apply([0., -5., 0.])
                 + lower.apply([0., -5., 0.]))
        ankles.append(ankle)
    floor = np.minimum(ankles[0][:, 1], ankles[1][:, 1])
    root[:, 1] = np.clip(-10. - floor, -5., .3)
    # During supported inversions estimate ground from wrists.
    inverted = shoulders[:, 1] < hips[:, 1] - .14
    if inverted.any():
        hand_height = np.min(points[:, [15, 16], 1], axis=1) - hips[:, 1]
        leg_length = np.linalg.norm(points[:, 23] - points[:, 25], axis=1)
        support = np.clip(-10. - hand_height * 5. / np.maximum(.22, leg_length), -1.5, 3.)
        root[inverted, 1] = support[inverted]
    positions["センター"] = root
    # An IK-enabled PMX rig still needs animated targets when stabilization is off.
    for i, label in enumerate(("左", "右")):
        target = root + ankles[i] + [(-.5 if not i else .5), 10., 0.]
        if feet:
            count += lock_contacts(target, seen[:, 27+i])
        positions[label+"足ＩＫ"] = target
    return positions, rotations, count


def detail_channels(samples, details, times, clock, smooth, rotations):
    data = [details.get(str(sample["ms"]), {}) for sample in samples]
    faces = [d.get("face", {}) for d in data]
    morphs = {}
    if any(faces):
        for name, labels in {"まばたき": ("eyeBlinkLeft", "eyeBlinkRight"), "あ": ("jawOpen",),
                             "にやり": ("mouthSmileLeft", "mouthSmileRight"),
                             "う": ("mouthPucker",), "びっくり": ("browInnerUp",)}.items():
            weights = [sum(face.get(k, 0.) for k in labels) / len(labels) for face in faces]
            morphs[name] = np.clip(resample(times, weights, clock, min(.35, smooth)), 0., 1.)
    for side, label, sign in (("left", "左", 1), ("right", "右", -1)):
        if not any(side in d for d in data):
            continue
        hands = np.array([d.get(side, np.zeros((21, 3))) for d in data])
        for finger, name in enumerate(("親指", "人指", "中指", "薬指", "小指")):
            first = 1 + finger * 4
            chain = hands[:, [0, first, first+1, first+2, first+3]]
            vectors = unit(np.diff(chain, axis=1), [1., 0., 0.])
            dots = (vectors[:, 1:] * vectors[:, :-1]).sum(axis=2)
            curls = resample(times, np.arccos(np.clip(dots, -1., 1.)), clock, smooth)
            for j, digit in enumerate("１２３" if finger else "０１２"):
                rotations[label + name + digit] = Rotation.from_euler("y", sign * np.clip(curls[:, j], 0, 1.45))
    return morphs


def write_vmd(path, start, count, positions, rotations, morphs):
    # Standard 30-fps VMD 0002. Dense linear interpolation avoids cubic overshoot.
    curve = bytes([20]*8 + [107]*8)
    interpolation = b"".join(curve[i:] + bytes(i) for i in range(4))
    bones = sorted(set(positions) | set(rotations))
    with Path(path).open("wb") as stream:
        stream.write(struct.pack("<30s20sI", b"Vocaloid Motion Data 0002", b"CAI", count * len(bones)))
        for name in bones:
            xyzw = rotations[name].as_quat() if name in rotations else Rotation.identity(count).as_quat()
            flip = (xyzw[1:] * xyzw[:-1]).sum(axis=1) < 0
            xyzw[1:] *= np.cumprod(np.where(flip, -1., 1.))[:, None]
            coords = positions.get(name, np.zeros((count, 3)))
            if not np.isfinite(coords).all() or not np.isfinite(xyzw).all():
                raise ValueError("Invalid pose values in captured motion.")
            for i in range(count):
                stream.write(struct.pack("<15sI7f64s", name.encode("cp932"), i + start,
                                         *coords[i], *xyzw[i], interpolation))
        stream.write(struct.pack("<I", count * len(morphs)))
        for name, values in morphs.items():
            for i, value in enumerate(values):
                stream.write(struct.pack("<15sIf", name.encode("cp932"), i + start, value))
        stream.write(bytes(16))  # Empty camera, light, self-shadow and visibility sections.


def credible_pose(sample):
    """Require supporting leg landmarks for head-down detections in cropped shots."""
    image = np.asarray(sample["image"])
    hip = image[[23, 24], 1].mean()
    shoulder = image[[11, 12], 1].mean()
    if shoulder <= hip + .04:
        return True
    return (0 < hip < 1 and image[0, 1] > shoulder
            and min(image[[25, 26, 27, 28], 1]) < hip - .035)


def solo_samples(tracks, primary):
    """Follow the primary dancer through fragmented IDs, selecting one whole pose at a time."""
    by_time = {}
    for track in tracks:
        for sample in track["samples"]:
            if credible_pose(sample):
                by_time.setdefault(sample["ms"], []).append((track["id"], sample))
    previous = primary
    poses = []
    ids = []
    for ms in sorted(by_time):
        def rank(item):
            identity, sample = item
            xy = np.asarray(sample["image"])
            visible = np.asarray(sample["world"])[[11, 12, 13, 14, 23, 24, 25, 26], 3].mean()
            torso_size = np.linalg.norm((xy[11] + xy[12] - xy[23] - xy[24]) * .5)
            center = xy[[11, 12, 23, 24]].mean(axis=0)
            return (visible + min(.6, torso_size) - .25 * np.linalg.norm(center - .5)
                    + .24 * (previous == identity) + .12 * (identity == primary))
        identity, pose = max(by_time[ms], key=rank)
        poses.append(pose)
        ids.append(identity)
        previous = identity
    return poses, ids


def limit_steps(values, limit):
    """Bidirectional speed limiting avoids direction-dependent drift after a discontinuity."""
    passes = []
    for order in (values, values[::-1]):
        filtered = order.copy()
        for i in range(1, len(filtered)):
            delta = filtered[i] - filtered[i-1]
            length = np.linalg.norm(delta)
            if length > limit:
                filtered[i] = filtered[i-1] + delta * (limit / length)
        passes.append(filtered)
    return .5 * (passes[0] + passes[1][::-1])


def clean_solo(positions, rotations, smooth):
    # Prevent zoom cuts from throwing the character across the virtual stage.
    for name, coords in positions.items():
        bound = .58 if name == "センター" else 1.28
        coords[:] = limit_steps(coords, bound)
    if smooth <= 0:
        return
    for name, rotation in rotations.items():
        q = rotation.as_quat()
        flips = np.sum(q[1:] * q[:-1], axis=1) < 0
        q[1:] *= np.cumprod(np.where(flips, -1., 1.))[:, None]
        # Reject one-frame limb inversions from occlusion and left/right swaps.
        q = gaussian_filter1d(q, .6 + smooth, axis=0, mode="nearest")
        q = limit_steps(unit(q, [0., 0., 0., 1.]), .30)
        rotations[name] = Rotation.from_quat(unit(q, [0., 0., 0., 1.]))


def convert(capture_json_path, output_vmd_path, options):
    doc = json.loads(Path(capture_json_path).read_text(encoding="utf-8-sig"))
    tracks = doc["tracks"]
    selected = int(options.get("track") or 0)
    track = max((t for t in tracks if not selected or t["id"] == selected),
                key=lambda t: len(t["samples"]), default=None)
    if not track or len(track["samples"]) < 3:
        raise ValueError("No usable performer track. Choose a clearer full-body shot.")
    samples = sorted(track["samples"], key=lambda s: s["ms"])
    solo = options.get("solo", False) and not selected
    identities = [track["id"]] * len(samples)
    if solo:
        samples, identities = solo_samples(tracks, track["id"])
        if len(samples) < 3:
            raise ValueError("Cannot resolve a full-body pose. Use a wider shot or import a VMD.")
    times = np.array([s["ms"] for s in samples])
    if np.any(np.diff(times) <= 0) or times[0] < 0 or times[-1] > 86400000:
        raise ValueError("Invalid capture times.")
    start, last = np.rint(times[[0, -1]] * .03).astype(int)
    if last <= start:
        raise ValueError("Motion track is too short for VMD.")
    clock = np.arange(start, last + 1) / .03
    smooth = np.clip(float(options.get("smooth", .5)), 0., 1.)
    world = np.array([s["world"] for s in samples], dtype=float)
    image = np.array([s["image"] for s in samples], dtype=float)
    if not np.isfinite(world).all() or not np.isfinite(image).all():
        raise ValueError("Invalid capture coordinates.")
    for index in range(33):
        valid = world[:, index, 3] >= .45
        if valid.any() and not valid.all():
            world[:, index, :3] = resample(times[valid], world[valid, index, :3], times, 0)
    # Preserve shot timing and hold the last pose during long detection gaps.
    sample_clock = clock.copy()
    for i in np.flatnonzero(np.diff(times) > 350):
        sample_clock[(clock > times[i]) & (clock < times[i + 1] - 16)] = times[i]
    points = resample(times, world[:, :, :3], sample_clock, smooth) * [1., -1., 1.]
    visible = resample(times, world[:, :, 3], sample_clock, 0) >= .45
    xy = resample(times, image, sample_clock, smooth) * [doc["aspect"], 1.]
    positions, rotations, contacts = body_channels(points, xy, visible, options.get("feet", True))
    if solo:
        clean_solo(positions, rotations, smooth)
    details = detail_capture(options, samples, tracks, identities) if options.get("expression", True) else {}
    morphs = detail_channels(samples, details, times, sample_clock, smooth, rotations)
    write_vmd(output_vmd_path, start, len(clock), positions, rotations, morphs)
    report = dict(track=track["id"], sourceIds=sorted(set(identities)), samples=len(samples), frames=len(clock), contacts=contacts, morphs=len(morphs),
                  bones=len(set(positions) | set(rotations)), gaps=int(sum(np.diff(times) > 350)),
                  faceSamples=sum("face" in d for d in details.values()),
                  handSamples=sum("left" in d or "right" in d for d in details.values()))
    print("VMD motion:", json.dumps(report), flush=True)
    return report
