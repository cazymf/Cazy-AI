"""Local shot registration and foreground estimation for a selected performer."""
import cv2
import numpy as np


class Camera:
    """Accumulate current-to-first similarities from background correspondences."""
    def __init__(self):
        self.previous = None
        self.matrix = np.eye(3)
        self.good = 0

    def update(self, image, mask):
        scale = min(1., 720 / max(mask.shape))
        gray = cv2.resize(cv2.cvtColor(image, cv2.COLOR_BGR2GRAY), None, fx=scale, fy=scale)
        free = cv2.resize(255 - mask, gray.shape[::-1], interpolation=cv2.INTER_NEAREST)
        previous = self.previous
        self.previous = gray, free
        if previous is None:
            return self.matrix.copy()
        old, old_free = previous
        p = cv2.goodFeaturesToTrack(old, 500, .012, 10, mask=old_free)
        if p is None or len(p) < 12:
            return self.matrix.copy()
        q, valid, error = cv2.calcOpticalFlowPyrLK(old, gray, p, None)
        back, ok, _ = cv2.calcOpticalFlowPyrLK(gray, old, q, None)
        x, y = np.rint(q[:, 0]).astype(int).T
        h, w = gray.shape
        keep = ((valid[:, 0] > 0) & (ok[:, 0] > 0) & (error[:, 0] < 30)
                & (np.linalg.norm(back[:, 0] - p[:, 0], axis=1) < 1.2)
                & (x >= 0) & (y >= 0) & (x < w) & (y < h)
                & (free[y.clip(0, h-1), x.clip(0, w-1)] > 0))
        if keep.sum() < 12:
            return self.matrix.copy()
        step, votes = cv2.estimateAffinePartial2D(q[keep], p[keep], method=cv2.RANSAC,
                                                  ransacReprojThreshold=1.8)
        if step is None or votes.sum() < max(10, keep.sum() * .55):
            return self.matrix.copy()
        spread = np.ptp(q[keep][votes.ravel() > 0, 0], axis=0)
        if min(spread / [w, h]) < .22 or not .9 < np.linalg.norm(step[0, :2]) < 1.1:
            return self.matrix.copy()
        if abs(step[1, 0]) > .15 or np.linalg.norm(step[:, 2]) > max(w, h) * .25:
            return self.matrix.copy()
        step[:, 2] /= scale
        candidate = self.matrix @ np.vstack((step, [0, 0, 1]))
        if .25 < np.linalg.det(candidate[:2, :2]) < 4:
            self.matrix = candidate
            self.good += 1
        return self.matrix.copy()


def camera_key(matrix, size):
    w, h = size
    dx, dy = (matrix[:2] @ [w / 2, h / 2, 1] - [w / 2, h / 2]) / h
    return [round(float(v), 7) for v in (matrix[0, 0], matrix[1, 0], dx, dy)]


def foreground_mask(depth, actor, points):
    """Nearer-than-torso regions connected to the scene outside the silhouette."""
    h, w = actor.shape
    core = np.zeros_like(actor)
    xy = (np.asarray(points)[[11, 12, 23, 24]] * [w, h]).astype(np.int32)
    cv2.fillConvexPoly(core, cv2.convexHull(xy), 255)
    visible = depth[(core > 0) & (actor > 0)]
    if visible.size < 24 or not np.isfinite(depth).all():
        return np.zeros_like(actor)
    lo, hi = np.percentile(depth[::4, ::4], (3, 97))
    if hi - lo < 1e-5:
        return np.zeros_like(actor)
    mid = np.median(visible)
    margin = max(.105 * (hi - lo), 3 * np.median(np.abs(visible - mid)))
    near = (depth > mid + margin).astype(np.uint8)
    # Require outside support, but allow a connected audience member to cover
    # the predicted legs even if the body detector includes the occluder.
    n, labels, stats, _ = cv2.connectedComponentsWithStats(near)
    areas = stats[:, cv2.CC_STAT_AREA]
    outside = np.bincount(labels[actor == 0], minlength=n)
    keep = (areas > max(25, w*h*.0008)) & (outside > areas * .25)
    keep[0] = False
    accepted = keep[labels] & ((actor == 0) | (depth > mid + margin * 2.1))
    mask = (accepted * 255).astype(np.uint8)
    return cv2.GaussianBlur(mask, (0, 0), max(1., h / 540))


class Depth:
    def __init__(self, model):
        import onnxruntime as ort
        options = ort.SessionOptions()
        options.enable_mem_pattern = False
        options.execution_mode = ort.ExecutionMode.ORT_SEQUENTIAL
        options.intra_op_num_threads = 4
        providers = ["CPUExecutionProvider"]
        if "DmlExecutionProvider" in ort.get_available_providers():
            providers.insert(0, "DmlExecutionProvider")
        self.session = ort.InferenceSession(str(model), sess_options=options, providers=providers)
        self.input = self.session.get_inputs()[0]
        self.provider = self.session.get_providers()[0]
        self.edge = self.input.shape[-1] if isinstance(self.input.shape[-1], int) else 518

    def __call__(self, image):
        rgb = cv2.resize(image, (self.edge, self.edge), interpolation=cv2.INTER_AREA)[:, :, ::-1]
        normal = (rgb / 255. - [.485, .456, .406]) / [.229, .224, .225]
        tensor = np.ascontiguousarray(normal.transpose(2, 0, 1)[None], np.float32)
        depth = self.session.run(None, {self.input.name: tensor})[0].squeeze()
        return cv2.resize(depth, image.shape[1::-1], interpolation=cv2.INTER_LINEAR)


def unique_target(point, anchor, rivals, radius):
    distance = np.linalg.norm(point - anchor)
    return distance < radius and all(np.linalg.norm(point - other) > distance + .12 * radius
                                     for other in rivals)


def square(image, center, extent):
    h, w = image.shape[:2]
    a = np.maximum(0, np.floor(center - extent / 2)).astype(int)
    b = np.minimum([w, h], np.ceil(center + extent / 2)).astype(int)
    if min(b-a) < 40:
        return None
    return image[a[1]:b[1], a[0]:b[0]], a, b-a


class Detail:
    """Associate local face and hand measurements to pose anchors, never by detection order."""
    def __init__(self, root):
        import mediapipe as mp
        self.mp = mp
        v = mp.tasks.vision
        def options(name):
            return mp.tasks.BaseOptions(model_asset_path=str(root / name))
        self.face = v.FaceLandmarker.create_from_options(v.FaceLandmarkerOptions(
            base_options=options("face.task"), num_faces=2, output_face_blendshapes=True))
        self.hands = v.HandLandmarker.create_from_options(v.HandLandmarkerOptions(
            base_options=options("hand.task"), num_hands=2))

    def close(self):
        self.face.close()
        self.hands.close()

    def image(self, bgr):
        return self.mp.Image(image_format=self.mp.ImageFormat.SRGB,
                             data=cv2.cvtColor(bgr, cv2.COLOR_BGR2RGB))

    def measure(self, frame, sample, others):
        scale = np.array(frame.shape[1::-1])
        points = np.asarray(sample["image"]) * scale
        seen = np.asarray(sample["world"])[:, 3]
        rivals = [np.asarray(s["image"]) * scale for s in others]
        torso = np.linalg.norm((points[11] + points[12] - points[23] - points[24]) / 2)
        result = {}
        if torso < 32:
            return result
        patch = square(frame, points[0], torso * 1.15)
        if patch and seen[0] >= .55:
            crop, origin, dims = patch
            faces = self.face.detect(self.image(crop))
            for landmarks, weights in zip(faces.face_landmarks, faces.face_blendshapes):
                nose = origin + dims * [landmarks[1].x, landmarks[1].y]
                if unique_target(nose, points[0], [r[0] for r in rivals], .23 * torso):
                    result["face"] = {c.category_name: round(c.score, 4) for c in weights
                                      if c.category_name != "_neutral" and np.isfinite(c.score)}
                    break
        for side, index in (("left", 15), ("right", 16)):
            if seen[index] < .5:
                continue
            patch = square(frame, .65 * points[index] + .35 * points[index+4], torso * 1.22)
            if not patch:
                continue
            crop, origin, dims = patch
            hands = self.hands.detect(self.image(crop))
            other = [points[31-index]] + [r[i] for r in rivals for i in (15, 16)]
            candidates = []
            for landmarks, world in zip(hands.hand_landmarks, hands.hand_world_landmarks):
                wrist = origin + dims * [landmarks[0].x, landmarks[0].y]
                if unique_target(wrist, points[index], other, .28 * torso):
                    bones = np.array([[p.x, p.y, p.z] for p in world])
                    if np.isfinite(bones).all():
                        candidates.append((np.linalg.norm(wrist - points[index]), bones.round(6).tolist()))
            if candidates:
                result[side] = min(candidates, key=lambda pair: pair[0])[1]
        return result
