"""Run with CAI_RIFE_EXE set and the Vector Motion Python for real GPU coverage."""

import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "quality-lab"))
import rife_retime as rife


class ContractTests(unittest.TestCase):
    def test_clock_long_range_and_constant_speed(self):
        # A full day at 240 fps must not require a list of 20,736,000 timestamps.
        job = dict(rifeClock=dict(firstFrame=0, knots=[]), frames=20736000, speed=1)
        times = rife._MotionClock(job, 240, 0, 86400_000_000)
        self.assertEqual((len(times), times[0], times[-1]), (20736000, 0, 86399995833))
        with self.assertRaises(IndexError):
            _ = times[len(times)]
        job.update(rifeClock=dict(firstFrame=72, knots=[]), frames=30, speed=.2)
        times = rife._MotionClock(job, 60, 310000, 650000)
        self.assertEqual((times[0], times[12], times[-1]), (550000, 590000, 646667))

    def test_frame_phase_after_front_trim(self):
        # 600→700 ms spans 3 frames at 24 fps, so the retained sample
        # starts 125 ms into the original clip, 25 ms into the new trim.
        job = dict(rifeClock=dict(firstFrame=0, knots=[], phase=600), frames=5, speed=1)
        times = rife._MotionClock(job, 24, 300000, 1200000)
        self.assertEqual((times[0], times[3]), (325000, 450000))
        job["rifeClock"].update(phase=-400, knots=[[300, .5, 0], [400, .5, 200]])
        times = rife._MotionClock(job, 24, 300000, 1200000)
        self.assertEqual((times[0], times[1]), (300000, 312500))
        for value in (-1001, 1001, False, .25, None):
            job["rifeClock"]["phase"] = value
            with self.assertRaises(ValueError):
                rife._MotionClock(job, 24, 300000, 1200000)

    def test_clock_clipped_curves(self):
        # Trim inside a descending ramp and cross a hold into a rising ramp.
        span = math.log(5) / .002
        origin = -math.log(.6) / .002
        knots = [[100, 1., -origin], [500, .2, span-origin],
                 [700, .2, span-origin+1000], [1100, 1., 2*span-origin+1000]]
        job = dict(rifeClock=dict(firstFrame=0, knots=knots), frames=156, speed=1)
        times = rife._MotionClock(job, 60, 300000, 1400000)
        self.assertEqual(times[0], 300000)
        self.assertEqual(times[60], round((500 + .2 * (1000-span+origin)) * 1000))
        self.assertEqual(times[150], round((1100 + 1500 - 2*span + origin) * 1000))
        self.assertEqual(list(times), sorted(times))
        for invalid in [knots[:1], knots[::-1], [[0, 0, 0], [100, 1, 1]],
                        [[0, 1, -300], [100, 1, -201]], [[0, 1, 0], [100, 1, 100]],
                        [[100, 1, float("nan")], [300, .2, 1]]]:
            with self.assertRaises(ValueError):
                rife._MotionClock(dict(job, rifeClock=dict(firstFrame=0, knots=invalid)), 60, 300000, 1400000)

    def test_phase_grid(self):
        self.assertEqual(rife._factor([(i, 0.) for i in range(40)]), 1)
        self.assertEqual(rife._factor([(0, .505), (1, .01), (1, .5), (2, .99)]), 2)
        for density in (2, 3, 4, 5, 10, 20):
            phases = [(i, n / density) for i in range(4) for n in range(density)]
            self.assertEqual(rife._factor(phases), density)

    def test_validation_and_cancellation(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get("CAI_RIFE_SCRATCH")) as temp:
            root = Path(temp)
            source, target = root / "source.mp4", root / "old.mkv"
            source.write_bytes(b"source")
            target.write_bytes(b"existing")
            job = dict(path=str(source), width=320, height=180, frames=2, retimeStream=0,
                       sourceStart=.1, sourceEnd=.2, rifeTimes=[.1, .15])
            request = dict(ffmpeg=sys.executable, ffprobe=sys.executable, fps=60)
            cancel = threading.Event()
            for key, value in (("width", 319), ("height", 0), ("frames", 3), ("frames", 0),
                               ("sourceStart", .11), ("sourceEnd", .14), ("retimeStream", -1),
                               ("rifeTimes", [.15, .13]), ("rifeTimes", [.1, float("nan")]),
                               ("rifeTimes", [[1], .12]), ("rifeTimes", [.1, float("inf")])):
                with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                    rife.render_rife(dict(job, **{key: value}), request, target, cancel, None)
            with self.assertRaisesRegex(ValueError, "separate"):
                rife.render_rife(job, request, source, cancel, None)
            with self.assertRaisesRegex(ValueError, "separate"):
                rife.render_rife(job, request, root, cancel, None)
            with self.assertRaisesRegex(RuntimeError, "RIFE v4.6"):
                rife.render_rife(job, request, target, cancel, None)
            cancel.set()
            with self.assertRaisesRegex(RuntimeError, "Cancelled"):
                rife.render_rife(job, request, target, cancel, None)
            self.assertEqual(target.read_bytes(), b"existing")
            self.assertEqual(source.read_bytes(), b"source")


def run_tool(*args, data=None):
    result = subprocess.run(args, input=data, capture_output=True, timeout=60,
                            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    if result.returncode:
        raise RuntimeError(result.stderr.decode(errors="replace")[-700:])
    return result.stdout


@unittest.skipUnless(os.environ.get("CAI_RIFE_EXE"), "Set CAI_RIFE_EXE for local Vulkan integration tests")
class IntegrationTests(unittest.TestCase):
    def setUp(self):
        import cv2
        import numpy as np
        cv2.setNumThreads(4)
        self.cv2, self.np = cv2, np
        directory = tempfile.TemporaryDirectory(dir=os.environ.get("CAI_RIFE_SCRATCH"))
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.out = self.root / "test output.mkv"
        self.width, self.height = 320, 180
        self.req = dict(ffmpeg=shutil.which("ffmpeg"), ffprobe=shutil.which("ffprobe"),
                        fps=60, rifeExe=os.environ["CAI_RIFE_EXE"])
        self.cancel = threading.Event()

    def clip(self, frames, rate, vf=None, name="native", color_range=None):
        path = self.root / (name + (".mkv" if vf else ".nut"))
        run_tool(self.req["ffmpeg"], "-v", "error", "-nostdin", "-f", "rawvideo",
                 "-s", f"{self.width}x{self.height}", "-pix_fmt", "bgr24", "-framerate", str(rate), "-i", "-",
                 *(["-vf", vf] if vf else []), "-fps_mode", "passthrough", "-c:v", "ffv1",
                 "-pix_fmt", "yuv420p", *(["-color_range", color_range] if color_range else []),
                 str(path), data=b"".join(f.tobytes() for f in frames))
        return path

    def moving(self, x):
        image = self.np.full((self.height, self.width, 3), 24, self.np.uint8)
        self.cv2.rectangle(image, (x - 29, 44), (x + 29, 130), (246, 246, 246), -1)
        return image

    def decode(self, path):
        raw = run_tool(self.req["ffmpeg"], "-nostdin", "-v", "error", "-xerror", "-i", str(path),
                       "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "yuv420p", "-")
        return self.np.frombuffer(raw, self.np.uint8).reshape(-1, self.height * 3 // 2, self.width)

    def render(self, source, times, end, start=0, abort=False, stream_index=0):
        job = dict(path=str(source), width=self.width, height=self.height, frames=len(times),
                   rifeTimes=times, sourceStart=start, sourceEnd=end, retimeStream=stream_index)
        progress, invocations = [], []
        original = subprocess.Popen

        def observe(args, **kwargs):
            if args[0] == self.req["rifeExe"]:
                invocations.append(int(args[args.index("-n") + 1]))
            return original(args, **kwargs)

        def update(fraction):
            progress.append(fraction)
            if abort and fraction >= .1:
                self.cancel.set()

        now = time.perf_counter()
        with patch.object(subprocess, "Popen", side_effect=observe):
            rife.render_rife(job, self.req, self.out, self.cancel, update)
        self.assertEqual(progress, sorted(progress))
        self.assertEqual(progress[-1], 1.)
        self.assertFalse(list(self.root.glob("rife-*")))
        print(f"{len(times)} requested frames, RIFE batches {invocations}, {time.perf_counter() - now:.3f}s")
        result = self.decode(self.out)
        self.assertEqual(len(result), len(times))
        return result, invocations

    def test_slow_normal_and_fast(self):
        source = self.clip([self.moving(44 + 18 * i) for i in range(12)], 30)
        native = self.decode(source)
        for speed, factor in ((.2, 10), (1, 2), (2, 1)):
            with self.subTest(speed=speed):
                count = len(native) * factor
                times = [i * speed / self.req["fps"] for i in range(count)]
                result, batches = self.render(source, times, .4)
                self.assertEqual(batches, [count] if factor > 1 else [])
                self.np.testing.assert_array_equal(result[::factor], native)
                self.np.testing.assert_array_equal(result[-factor:], self.np.repeat(native[-1:], factor, axis=0))
                x = self.np.array([self.np.where(f[:self.height] > 145)[1].mean() for f in result])
                expected = 44 + 18 * self.np.minimum(self.np.arange(count) / factor, len(native) - 1)
                worst = abs(x - expected).max()
                print(f"speed {speed:g}x, peak centre error {worst:.3f} pixels")
                self.assertLess(worst, 2.)

    def test_timestamps_across_batches(self):
        frames = [self.moving(44 + 4 * i) for i in range(58)]
        source = self.clip(frames, 1000, "setpts='if(lt(N,25),N*40,1000+(N-25)*20)'")
        native = self.decode(source)
        metadata = run_tool(self.req["ffprobe"], "-v", "error", "-show_entries", "frame=pts_time",
                            "-of", "json", str(source))
        pts = [float(frame["pts_time"]) for frame in json.loads(metadata)["frames"]]
        self.assertEqual(pts[24:27], [.96, 1., 1.02])
        times = [t for a, b in zip(pts, pts[1:]) for t in (a, (a + b) / 2)] + [pts[-1]]
        result, batches = self.render(source, times, pts[-1] + .02)
        self.assertGreaterEqual(len(batches), 2)
        self.assertLess(len(batches), 5)
        self.np.testing.assert_array_equal(result[::2], native)
        x = self.np.array([self.np.where(f[:self.height] > 145)[1].mean() for f in result])
        self.assertLess(abs(x - 44 - 2 * self.np.arange(len(times))).max(), 1.75)

    def test_cut_and_trim(self):
        colors = [(0, 0, 255)] * 2 + [(255, 0, 0)] * 2 + [(0, 255, 255)] + [(0, 255, 0)] * 2
        source = self.clip([self.np.full((self.height, self.width, 3), c, self.np.uint8) for c in colors], 40)
        native = self.decode(source)
        result, batches = self.render(source, [.05, .055, .0625, .075, .080, .089, .099, .1, .105, .120],
                                      .125, start=.05)
        self.assertEqual(batches, [])
        self.np.testing.assert_array_equal(result, native[[2, 2, 2, 3, 3, 3, 3, 4, 4, 4]])

    def test_saturated_colors_stable_across_real_and_generated_frames(self):
        # A moving region forces inference. The unchanged bars expose color
        # flutter between direct YUV frames and the model's RGB round trips.
        bars = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 0, 255),
                (0, 255, 255), (255, 255, 0), (255, 128, 0), (122, 0, 255)]
        frames = [self.moving(60 + i * 14) for i in range(4)]
        for frame in frames:
            for i, color in enumerate(bars):
                frame[:88, i * 40:(i + 1) * 40] = color
        for space in ("bt709", "smpte170m"):
            for level in ("tv", "pc"):
                with self.subTest(space=space, level=level):
                    vf = (f"scale=out_color_matrix={space}:out_range={level},format=yuv420p,"
                          f"setparams=colorspace={space}:range={level}:color_primaries={space}:color_trc={space}")
                    source = self.clip(frames, 25, vf, space + level, level)
                    result, batches = self.render(source, [i / 100 for i in range(16)], .16)
                    self.assertEqual(batches, [16])
                    self.np.testing.assert_array_equal(result[::4], self.decode(source))
                    for file in (source, self.out):
                        output = run_tool(self.req["ffprobe"], "-v", "error", "-show_entries",
                                          "stream=color_space,color_transfer,color_primaries,color_range",
                                          "-of", "json", str(file))
                        self.assertEqual(json.loads(output)["streams"][0],
                                         dict(color_space=space, color_transfer=space,
                                              color_primaries=space, color_range=level))
                    planes = self.np.split(result.reshape(len(result), -1),
                                           (self.width * self.height, self.width * self.height * 5 // 4), axis=1)
                    for plane, step in zip(planes, (1, 2, 2)):
                        rows = plane.reshape(len(result), -1, self.width // step)[:, 16 // step:64 // step]
                        delta = rows.astype(self.np.int16) - rows[:1]
                        centers = delta.reshape(len(result), len(rows[0]), 8, 40 // step)[:, :, :, 8 // step:32 // step]
                        self.assertLessEqual(abs(centers).max(), 2)

    def test_unsupported_hdr_or_high_bit_depth_preserves_previous_output(self):
        self.out.write_bytes(b"previous")
        for transfer, fmt, reason in (("smpte2084", "yuv420p", "HDR"), ("arib-std-b67", "yuv420p", "HDR"),
                                      ("bt709", "yuv420p10le", "high bit depth")):
            with self.subTest(transfer=transfer, fmt=fmt):
                source = self.root / f"{transfer}.mkv"
                run_tool(self.req["ffmpeg"], "-nostdin", "-v", "error", "-f", "lavfi", "-i",
                         f"color=size=320x180:rate=25:duration=0.08,format={fmt},setparams=color_trc={transfer}",
                         "-c:v", "ffv1", str(source))
                with self.assertRaisesRegex(RuntimeError, reason):
                    self.render(source, [0., .02, .04], .08)
                self.assertEqual(self.out.read_bytes(), b"previous")
                self.assertFalse(list(self.root.glob("rife-*")))

    def test_selected_stream_and_offset_seek(self):
        native = self.clip([self.moving(44 + 4 * i) for i in range(40)], 25)
        source = self.root / "offset.mkv"
        run_tool(self.req["ffmpeg"], "-v", "error", "-nostdin", "-i", str(native),
                 "-f", "lavfi", "-i", "anullsrc=r=48000:cl=stereo:d=1.6", "-map", "1:a", "-map", "0:v",
                 "-c:a", "pcm_s16le", "-c:v", "copy", "-output_ts_offset", "1.5", str(source))
        result, batches = self.render(source, [1., 1.01, 1.02, 1.03, 1.04, 1.04, 1.08], 1.2, start=.4, stream_index=1)
        expected = self.decode(native)
        self.assertEqual(len(batches), 1)
        self.np.testing.assert_array_equal(result[[0, 4, 5, 6]], expected[[25, 26, 26, 27]])

    def test_one_source_frame_and_output(self):
        source = self.clip([self.moving(50)], 30)
        result, batches = self.render(source, [0.], .033)
        self.assertEqual(batches, [])
        self.np.testing.assert_array_equal(result, self.decode(source))

    def test_cancel_or_bad_range_keeps_previous_output(self):
        source = self.clip([self.moving(44 + 18 * i) for i in range(12)], 30)
        self.out.write_bytes(b"original")
        with self.assertRaisesRegex(RuntimeError, "Cancelled"):
            self.render(source, [i / 300 for i in range(120)], .4, abort=True)
        self.cancel.clear()
        with self.assertRaisesRegex(RuntimeError, "ended|no video"):
            self.render(source, [.8, .9], 1.)
        self.assertEqual(self.out.read_bytes(), b"original")
        self.assertFalse(list(self.root.glob("rife-*")))


if __name__ == "__main__":
    unittest.main()
