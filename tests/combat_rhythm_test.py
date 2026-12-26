"""Video-only timing tests. The decoded fixtures are generated locally, no footage required."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
from unittest import TestCase, main
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/"tools"/"motion-studio"))
import combat_rhythm as rhythm


def tool(name):
    supplied = os.environ.get("CAI_"+name.upper())
    local = ROOT/"tools"/"ffmpeg"/(name+".exe")
    return supplied or (str(local) if local.is_file() else shutil.which(name))


FF = tool("ffmpeg")
FP = tool("ffprobe")
W, H = rhythm.W, rhythm.H
PLANE = W*H


def plate(style, x=None, pan=0):
    """Two patterned backdrops and a moving, soft-edged subject."""
    values = [28+((k%W+pan)%W*19+k//W*19)%61 for k in range(PLANE)]
    if style:
        values = [236-v for v in values]
    if x is not None:
        for y in range(8, 33):
            for u in range(x, x+10):
                values[y*W+u] = (23 if style else 222)+(u-x)*2
    return bytes(values)+bytes([94 if style else 148])*(PLANE//2)


def solid(y, c=128):
    return bytes([y])*PLANE+bytes([c])*(PLANE//2)


def fixture():
    """Burst centers 11 and 48, flash 27, cut 36, blackout 62–67, dissolve 74–84."""
    rows = []
    for n in range(90):
        if n < 36:
            x = 8+sum(dx for k, dx in enumerate((1, 2, 3, 9, 4, 2), 8) if n >= k)
            frame = plate(0, x)
            if n == 27:
                frame = solid(255)
        else:
            x = 44-sum(dx for k, dx in enumerate((1, 2, 4, 10, 3, 1), 45) if n >= k)
            frame = plate(1, x)
            if 62 <= n <= 67:
                frame = solid(0)
            if n >= 74:
                u = min(1., (n-73)/11.)
                frame = bytes(round(a*(1.-u)+b*u) for a, b in zip(frame, plate(0, 14)))
        rows.append(frame)
    return rows


def encode(path, frames, fps=30, extra=()):
    command = [FF, "-nostdin", "-hide_banner", "-loglevel", "error", "-threads", "1",
               "-f", "rawvideo", "-video_size", f"{W}x{H}", "-pixel_format", "yuv420p",
               "-framerate", str(fps), "-i", "pipe:0", "-filter_threads", "1", "-an",
               *extra, "-c:v", "ffv1", "-color_range", "pc", "-threads", "1", str(path)]
    subprocess.run(command, input=b"".join(frames), check=True, timeout=15,
                   creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))


class LocalLimits(TestCase):
    def test_reject_path_and_timing_before_starting_tools(self):
        invalid = ["", "https://example.invalid/m.mp4", "file://host/test", "pipe:0",
                   "concat:a|b", r"\\host\share\x.mp4", "//host/share/x.mp4",
                   r"\\?\C:\clip.mp4", "clip.mp4:secondary", "bad\x00file"]
        with patch.object(rhythm.subprocess, "Popen") as launch:
            for name in invalid:
                with self.subTest(name=name), self.assertRaises(ValueError):
                    rhythm.analyze(name, 0, 1000, 30, FF, FP)
            for values in ((-1, 1000, 30), (0, 999, 24), (0, 30001, 30), (0, 1200, 25),
                           (0, 1200, 30.), (False, 1000, 60), (0, 1.e25, 60)):
                with self.assertRaises(ValueError):
                    rhythm.analyze(__file__, *values, FF, FP)
            with self.assertRaises(InterruptedError):
                rhythm.analyze(__file__, 0, 1000, 30, FF, FP, lambda: True)
            launch.assert_not_called()

    def test_worker_bounds_and_child_reaping(self):
        children = []
        real = subprocess.Popen

        def start(command, **kwargs):
            self.assertEqual(getattr(subprocess, "CREATE_NO_WINDOW", 0), kwargs["creationflags"])
            children.append(real(command, **kwargs))
            return children[-1]

        slow = [sys.executable, "-B", "-c", "import time; time.sleep(8)"]
        bulk = [sys.executable, "-B", "-c", "import sys; sys.stdout.buffer.write(b'x'*100000)"]
        with patch.object(rhythm.subprocess, "Popen", side_effect=start):
            with self.assertRaises(InterruptedError):
                rhythm._run(slow, 1024, 5, lambda: bool(children))
            with self.assertRaisesRegex(RuntimeError, "timed out"):
                rhythm._run(slow, 1024, .1, lambda: False)
            with self.assertRaises(RuntimeError):
                rhythm._run(bulk, 1024, 5, lambda: False)
        self.assertEqual(3, len(children))
        self.assertTrue(all(p.poll() is not None and p.stdout.closed for p in children))


class ReferenceTiming(TestCase):
    def setUp(self):
        if not FF or not FP:
            self.skipTest("Set CAI_FFMPEG and CAI_FFPROBE to run decoded video checks.")
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)

    def test_motion_peaks_exclude_dark_flash_and_dissolve(self):
        path = self.folder/"短い test vidéo.mkv"
        encode(path, fixture())
        for fps in (24, 30, 60):
            with self.subTest(fps=fps):
                report = rhythm.analyze(path, 0, 3000, fps, FF, FP)
                self.assertEqual(3*fps, report["sampled"])
                self.assertEqual([], report["warnings"])
                grid = lambda n: (n*fps+29)//30
                self.assertEqual([grid(11), grid(48)], [p["frame"] for p in report["bursts"]])
                self.assertTrue(all(0 < b["strength"] <= 1 for b in report["bursts"]))
                self.assertEqual([grid(36)], report["cuts"])
                self.assertEqual([[grid(62), grid(68)-1]], report["dark"])
                self.assertTrue(any(i <= grid(27) <= j for i, j in report["transitions"]))
                self.assertTrue(any(i <= grid(78) <= j for i, j in report["transitions"]))
                self.assertTrue(any(i <= grid(21) <= j for i, j in report["holds"]))
                self.assertGreater(report["repeats"], fps)
                self.assertNotIn(path.name, json.dumps(report, ensure_ascii=False, allow_nan=False))
        partial = rhythm.analyze(path, 2500, 1000, 30, FF, FP)
        self.assertEqual(15, partial["sampled"])
        self.assertEqual([], partial["bursts"])
        self.assertTrue(any("15" in w for w in partial["warnings"]))

    def test_vfr_hold_and_moved_time_origin(self):
        rows = [plate(int(i >= 18)) for i in range(60)]
        select = r"select=eq(n\,0)+eq(n\,18)+eq(n\,24)+gte(n\,27)"
        for name, extra in (("vfr", ("-vf", select, "-fps_mode", "passthrough")),
                            ("offset", ("-output_ts_offset", "5.2"))):
            path = self.folder/(name+".mkv")
            encode(path, rows, extra=extra)
            for start, fps, cut in ((0, 30, 18), (250, 30, 11), (251, 60, 21), (580, 30, 1)):
                with self.subTest(name=name, start=start):
                    report = rhythm.analyze(path, start, 1000, fps, FF, FP)
                    self.assertEqual(fps, report["sampled"])
                    self.assertEqual([cut], report["cuts"])
                    self.assertEqual(fps-2, report["repeats"])
                    self.assertEqual([], report["bursts"])
            with self.assertRaises((ValueError, RuntimeError)):
                rhythm.analyze(path, 3000, 1000, 30, FF, FP)

    def test_pan_hue_cut_and_repeated_drawings(self):
        for name, rows, cuts in (("pan", [plate(0, pan=n) for n in range(60)], []),
                                 ("color", [solid(90, 100)]*30+[solid(90, 160)]*30, [30]),
                                 ("still", [plate(i%2) for i in range(4) for _ in range(15)], [15, 30, 45])):
            path = self.folder/(name+".mkv")
            encode(path, rows)
            result = rhythm.analyze(path, 0, 2000, 30, FF, FP)
            self.assertEqual(cuts, result["cuts"])
            self.assertEqual([], result["bursts"])
            self.assertTrue(result["warnings"])

    def test_disallow_disguised_playlist(self):
        path = self.folder/"list.mp4"
        # A local, generated reference must remain invalid even if an
        # FFmpeg build supports the concat demuxer and the target exists.
        encode(self.folder/"ok.mkv", [plate(0)]*30)
        path.write_text("ffconcat version 1.0\nfile ok.mkv\n", encoding="utf-8")
        with self.assertRaises((ValueError, RuntimeError)) as caught:
            rhythm.analyze(path, 0, 1000, 30, FF, FP)
        self.assertNotIn(str(path), str(caught.exception))

    def test_cancel_in_decode_and_real_commands(self):
        path = self.folder/"local.mkv"
        encode(path, fixture())
        processes = []
        real = subprocess.Popen

        def start(command, **kwargs):
            self.assertEqual("file", command[command.index("-protocol_whitelist")+1])
            self.assertIn("-format_whitelist", command)
            self.assertIn("-max_pixels", command)
            self.assertNotIn("network", command)
            self.assertEqual(subprocess.DEVNULL, kwargs["stdin"])
            processes.append(real(command, **kwargs))
            return processes[-1]

        with patch.object(rhythm.subprocess, "Popen", side_effect=start), self.assertRaises(InterruptedError):
            rhythm.analyze(path, 0, 3000, 60, FF, FP, lambda: len(processes) == 2)
        self.assertEqual(2, len(processes))
        self.assertTrue(all(p.poll() is not None and p.stdout.closed for p in processes))
        self.assertEqual("pipe:1", processes[-1].args[-1])


if __name__ == "__main__":
    main()
