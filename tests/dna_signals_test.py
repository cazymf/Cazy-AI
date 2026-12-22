"""Run with the Motion Studio Python and CAI_FFMPEG or ffmpeg on PATH."""
import os
from pathlib import Path
import sys
import tempfile
import unittest

import cv2
import numpy as np
from scipy.io.wavfile import write

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "motion-studio"))
import dna_signals as dna

FFMPEG = os.environ.get("CAI_FFMPEG", "ffmpeg")


def tick(progress, _):
    assert 0 <= progress <= 1


class SignalsTest(unittest.TestCase):
    def test_pulse_and_silence(self):
        with tempfile.TemporaryDirectory() as td:
            p = Path(td) / "pulse.wav"
            samples = np.zeros(10 * dna.RATE, np.float32)
            write(p, dna.RATE, samples)
            silence = dna.analyze_audio(p, FFMPEG, 10, tick)
            self.assertEqual(silence["beats"], [])
            for t in range(4000, len(samples), 8000):
                samples[t:t+1000] = np.sin(np.arange(1000) * .04)
            write(p, dna.RATE, samples)
            result = dna.analyze_audio(p, FFMPEG, 10, tick)
            self.assertAlmostEqual(result["bpm"], 120, delta=1)
            self.assertGreater(result["confidence"], .6)
            self.assertEqual(len(result["downbeats"]), 5)
            np.testing.assert_allclose(result["beats"], np.arange(.25, 10, .5), atol=.03)

    @unittest.skipUnless((dna.PACK / dna.WHEEL).is_file(), "run dna_signals.py --install-ocr first")
    def test_moving_title(self):
        with tempfile.TemporaryDirectory() as td:
            path = str(Path(td) / "moving.avi")
            writer = cv2.VideoWriter(path, cv2.VideoWriter_fourcc(*"MJPG"), 10, (640, 360))
            self.assertTrue(writer.isOpened())
            for i in range(10):
                frame = np.zeros((360, 640, 3), np.uint8)
                cv2.putText(frame, "HELLO WORLD", (50+i*4, 170), cv2.FONT_HERSHEY_SIMPLEX,
                            2, (255, 255, 255), 4)
                writer.write(frame)
            writer.release()
            titles = dna.extract_titles(path, [], 1, tick)
            self.assertEqual(len(titles), 1)
            self.assertEqual(titles[0]["text"].replace(" ", ""), "HELLOWORLD")
            samples = titles[0]["samples"]
            self.assertGreater(samples[-1]["x"], samples[0]["x"] + .02)


if __name__ == "__main__":
    unittest.main()
