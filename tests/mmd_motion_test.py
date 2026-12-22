"""VMD binary layout, track selection, stabilization and detailed motion regressions."""
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "motion-studio"))
from mmd_motion import convert, lock_contacts, resample, credible_pose


def performer():
    samples = []
    for ms in (0, 100, 200, 300):
        world = np.zeros((33, 4))
        world[:, 3] = 1
        for offset, sign in enumerate((1, -1)):
            for index, x, y in ((7, .08, -.7), (11, .2, -.55), (13, .34, -.35),
                                (15, .4, -.2), (23, .1, 0), (25, .1, .45), (27, .1, .9)):
                world[index + offset, :2] = (x * sign, y)
        world[13, 1] -= ms * .001
        image = world[:, :2] * .4 + .5
        samples.append(dict(ms=ms, world=world.tolist(), image=image.tolist()))
    return dict(id=2, samples=samples)


class MotionTest(unittest.TestCase):
    def test_motion(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "motion.json"
            output = path.with_suffix(".vmd")
            path.write_text(json.dumps(dict(aspect=1., tracks=[performer()])))
            with self.assertRaises(ValueError):
                convert(path, output, dict(track=5))
            hand = np.zeros((21, 3))
            hand[5:9, :2] = [[.05, 0], [.06, 0], [.06, .02], [.06, .03]]
            detail = {"100": {"face": {"jawOpen": .72}, "left": hand.tolist()}}
            result = convert(path, output, dict(details=detail, smooth=0))
            self.assertEqual(result["frames"], 10)
            self.assertEqual(result["contacts"], 2)
            self.assertEqual(result["morphs"], 5)
            data = output.read_bytes()
            self.assertTrue(data.startswith(b"Vocaloid Motion Data 0002"))
            n, = struct.unpack_from("<I", data, 50)
            keys = {}
            for i in range(n):
                name, frame, *pose = struct.unpack_from("<15sI7f", data, 54 + 111*i)
                keys[name.rstrip(b"\0").decode("cp932"), frame] = pose
                self.assertAlmostEqual(np.linalg.norm(pose[3:]), 1., places=5)
            self.assertNotEqual(keys["左腕", 0], keys["左腕", 9])
            self.assertNotEqual(keys["左人指２", 0], keys["左人指２", 3])
            self.assertEqual(keys["左足ＩＫ", 0], keys["左足ＩＫ", 9])
            self.assertEqual(struct.unpack_from("<I", data, 54 + n*111), (50,))
            self.assertEqual(len(data), 54 + 111*n + 4 + 50*23 + 16)

    def test_solo_follows_fragments_and_respects_requested_id(self):
        first = performer()
        second = performer()
        second["id"] = 3
        for sample in second["samples"]:
            sample["ms"] += 300
            for xy in sample["image"]:
                xy[0] += 1.
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "split.json"
            output = path.with_suffix(".vmd")
            path.write_text(json.dumps(dict(aspect=1., tracks=[first, second])))
            solo = convert(path, output, dict(solo=True))
            self.assertEqual(solo["samples"], 7)
            self.assertEqual(solo["sourceIds"], [2, 3])
            self.assertEqual(solo["frames"], 19)
            chosen = convert(path, output, dict(solo=True, track=2))
            self.assertEqual(chosen["sourceIds"], [2])
            self.assertEqual(chosen["frames"], 10)

    def test_cropped_false_inversion(self):
        pose = performer()["samples"][0]
        self.assertTrue(credible_pose(pose))
        for index in (23, 24):
            pose["image"][index][1] = .05
        self.assertFalse(credible_pose(pose))
        for index in (23, 24):
            pose["image"][index][1] = .19
        pose["image"][27][1] = .08
        self.assertTrue(credible_pose(pose))

    def test_ground_and_smoothing(self):
        ankle = np.zeros((9, 3))
        ankle[:, 0] = np.arange(9) * .03
        ankle[6:, 1] = 1
        self.assertEqual(lock_contacts(ankle, np.ones(9, dtype=bool)), 1)
        np.testing.assert_equal(ankle[0], ankle[3])
        self.assertEqual(ankle[8, 1], 1.)
        jitter = np.sin(np.arange(20) * 2)
        filtered = resample(np.arange(20), jitter, np.arange(20), .7)
        self.assertLess(np.std(filtered), np.std(jitter) / 2)


if __name__ == "__main__":
    unittest.main()
