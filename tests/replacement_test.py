"""Local tests using the 3D Studio Python environment. No external media required."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

import cv2
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "motion-studio"))
from replace import prepare, selected_samples


class Replacement(unittest.TestCase):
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
