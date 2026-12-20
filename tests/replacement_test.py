"""Local tests using the 3D Studio Python environment. No external media required."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

import cv2
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "motion-studio"))
from replace import prepare, selected_samples, bridge_details
from vision import Camera, foreground_mask, unique_target


class Replacement(unittest.TestCase):
    def test_pan_roll_zoom(self):
        rng = np.random.default_rng(12)
        base = rng.integers(0, 256, (360, 640, 3), dtype=np.uint8)
        base = cv2.GaussianBlur(base, (5, 5), 0)
        camera = Camera()
        mask = np.zeros(base.shape[:2], np.uint8)
        mask[50:310, 230:440] = 255
        for i in range(31):
            affine = cv2.getRotationMatrix2D((320, 180), i * .12, 1 + i * .002)
            affine[:, 2] += (i * 1.3, -i * .4)
            image = cv2.warpAffine(base, affine, (640, 360))
            image[mask > 0] = (i * 5, 20, 150)
            estimate = camera.update(image, mask)
        expected = np.vstack((affine, [0, 0, 1]))
        points = np.array([[60, 80, 1], [320, 180, 1], [570, 320, 1]]).T
        error = np.linalg.norm(estimate @ expected @ points - points, axis=0).max()
        print(f"Pan, zoom, roll: maximum error {error:.2f}px, {camera.good}/30 accepted")
        self.assertLess(error, 3.)
        self.assertTrue(np.allclose(camera.update(np.zeros_like(base), mask), estimate))

    def test_depth(self):
        z = np.zeros((160, 240), np.float32)
        body = np.zeros_like(z, np.uint8)
        body[20:145, 80:150] = 255
        z[body > 0] = 3
        z[80:120, 100:120] = 8
        z[120:, :65] = 7
        pose = [[0, 0]] * 33
        pose[11], pose[12], pose[23], pose[24] = (.4,.22), (.6,.22), (.4,.6), (.6,.6)
        alpha = foreground_mask(z, body, pose)
        self.assertEqual(alpha[100,110], 0)
        self.assertEqual(alpha[135,40], 255)
        self.assertLessEqual(abs(np.argmax(alpha[:,40] > 127) - 120), 2)
        self.assertFalse(foreground_mask(z*0, body, pose).any())

    def test_ambiguous_wrist(self):
        anchor = np.array([30., 45.])
        self.assertFalse(unique_target(anchor, anchor, [anchor + 1], 20))
        self.assertTrue(unique_target(anchor, anchor, [anchor + 20], 20))

    def test_detail_gaps(self):
        measurements = {"0": {"face": {"jawOpen": .2}}, "50": {}, "100": {"face": {"jawOpen": .6}},
                        "200": {}, "400": {"face": {"jawOpen": .1}}}
        bridge_details(measurements)
        self.assertAlmostEqual(measurements["50"]["face"]["jawOpen"], .4)
        self.assertEqual(measurements["200"], {})

    def test_identity(self):
        data = {"tracks": [{"id": i, "samples": [{"ms": t, "mask": str(i)} for t in (0, 100)]}
                           for i in (1, 2)]}
        job = {"assignments": [{"tracks": [1]}], "swaps": [{"a": 1, "b": 2, "ms": 100}]}
        self.assertEqual([s["mask"] for s in selected_samples(data, job)], ["1", "2"])
        job["assignments"].append({"tracks": [2]})
        with self.assertRaises(ValueError):
            selected_samples(data, job)

    def test_background_and_missing_pose(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            video = root / "shot.avi"
            writer = cv2.VideoWriter(str(video), cv2.VideoWriter_fourcc(*"MJPG"), 30, (320, 180))
            self.assertTrue(writer.isOpened())
            samples = []
            for i in range(16):
                frame = np.full((180, 320, 3), 80, np.uint8)
                x = 45 + i * 8
                frame[40:170, x:x+25] = (0, 0, 255)
                frame[40:120, 260:290] = (0, 255, 0)
                writer.write(frame)
                mask = np.zeros(frame.shape[:2], np.uint8)
                mask[40:170, x:x+25] = 255
                name = f"{i}.png"
                (root / name).write_bytes(cv2.imencode(".png", mask)[1].tobytes())
                samples.append({"ms": round(i*1000/30), "mask": name})
            writer.release()
            source = video.read_bytes()
            capture = root / "capture.json"
            data = {"duration_ms": 533, "aspect": 16/9, "tracks": [{"id": 1, "samples": samples}]}
            capture.write_text(json.dumps(data))
            job = root / "job.json"
            job.write_text(json.dumps({"capture": str(capture), "reference": str(video),
                                       "assignments": [{"tracks": [1]}], "foreground": 20}))
            config = job.read_text()
            job.write_text(json.dumps(dict(json.loads(config), depth=True, runtime=folder)))
            with self.assertRaisesRegex(ValueError, "Missing detail"):
                prepare(job)
            job.write_text(config)
            prepare(job)
            frames = sorted((root / "background").glob("*.png"))
            self.assertEqual(len(frames), 16)
            result = cv2.imdecode(np.frombuffer(frames[0].read_bytes(), np.uint8), cv2.IMREAD_COLOR)
            self.assertLess(abs(int(result[320, 220, 2]) - 80), 12)
            self.assertGreater(result[320, 1100, 1], 225)
            self.assertGreater(result[640, 220, 2], 225)
            self.assertEqual(source, video.read_bytes())
            del samples[2:14]
            capture.write_text(json.dumps(data))
            with self.assertRaisesRegex(ValueError, "Missing dancer"):
                prepare(job)


if __name__ == "__main__":
    unittest.main()
