"""Quality Lab regression cases that run without Qt, a GPU or media tools."""
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
import zipfile
from types import SimpleNamespace
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools" / "quality-lab"), str(ROOT / "third_party" / "cazy-studio-quality")]

import quality_worker as worker
import quality_compat as compat
import studio_tools_launcher as launcher
from quality_compat import normalize_motion, require_sdr_input, temporal_command, verify_frames


class SourceColorTests(unittest.TestCase):
    def test_source_probe(self):
        for stream in ({"color_transfer": "smpte2084"}, {"color_transfer": "arib-std-b67"},
                       {"color_primaries": "smpte432"}, {"color_space": "bt2020nc"},
                       {"side_data_list": [{"side_data_type": "DOVI configuration record"}]},
                       {"codec_tag_string": "dvh1"}, {"side_data_list": [{"side_data_type": "Mastering display metadata"}]}):
            with self.subTest(stream=stream), patch("quality_compat.subprocess.run") as run:
                run.return_value.stdout = json.dumps({"streams": [stream]})
                with self.assertRaisesRegex(ValueError, "SDR"):
                    require_sdr_input("ffprobe", "test.mkv")
        with patch("quality_compat.subprocess.run") as run:
            for stream in ({}, {"color_transfer": "bt709"}, {"color_space": "smpte170m"}):
                run.return_value.stdout = json.dumps({"streams": [stream]})
                require_sdr_input("ffprobe", "test.mkv")
            for bad in ("{}", "not JSON", '{"streams":[]}', '{"streams":[null]}',
                        '{"streams":[{"side_data_list":[null]}]}'):
                run.return_value.stdout = bad
                with self.assertRaisesRegex(ValueError, "FFprobe"):
                    require_sdr_input("ffprobe", "test.mkv")


class EndpointTests(unittest.TestCase):
    def test_only_generated_video_passes_change(self):
        original = ["ffmpeg", "-t", "1", "-vf", "fps=60,scale=640:360,format=yuv420p", "-r", "60", "out.mp4"]
        self.assertIs(temporal_command(original, 1., 60), original)
        self.assertIs(temporal_command(original, None, None), original)
        ai = ["rife-ncnn-vulkan", "-i", "frames", "-o", "rife"]
        self.assertIs(temporal_command(ai, None, None), ai)
        cut = ["ffmpeg", "-t", ".206", "-vf", "fps=24,crop=48:48", "-start_number", "0", "%08d.png"]
        bounded = temporal_command(cut, .206, 24)
        self.assertEqual(bounded[4], "settb=AVTB,trim=end=0.206000,fps=24:start_time=0:eof_action=pass,trim=end_frame=5,crop=48:48")
        self.assertEqual(cut[4], "fps=24,crop=48:48")

    def test_only_the_exact_ai_sequence_bypasses_cadence(self):
        graph = "eq=saturation=1.05,fps=60,tmix=frames=4,scale=160:90,format=yuv420p"
        sequence = ["ffmpeg", "-framerate", "60.00000000", "-start_number", "1", "-i", "%08d.png",
                    "-ss", "0", "-t", "1", "-i", "audio.mkv", "-vf", graph, "-r", "60", "-t", "1", "out.mp4"]
        corrected = temporal_command(sequence, 1., 60)
        self.assertEqual(corrected[:14], sequence[:14])
        self.assertEqual(corrected[14], graph.replace("fps=60", "null") + ",trim=end_frame=60")
        self.assertEqual(corrected[15:], sequence[15:])
        for hz in (24, 30, 59.94, 120):
            with self.subTest(hz=hz):
                sequence[2] = str(hz)
                converted = temporal_command(sequence, 1., 60)
                self.assertIn("fps=60", converted[14])
                self.assertNotIn(",null,", converted[14])
        # A filter after the canvas must never be mistaken for the source sampler.
        sequence[2] = "60"
        sequence[14] = "scale=160:90,fps=60,format=yuv420p"
        self.assertIn("scale=160:90,fps=60", temporal_command(sequence, 1., 60)[14])

    def test_fractional_end_and_filtered_video_retain_the_last_distinct_picture(self):
        import shutil
        import subprocess
        ff = shutil.which("ffmpeg")
        if not ff:
            self.skipTest("FFmpeg not on PATH")
        filters = subprocess.check_output([ff, "-hide_banner", "-filters"], timeout=15)
        # The base distribution has no eq. The optional 7.1 build must
        # exercise the combination that lost the last frame in Ultra.
        grade = "eq=saturation=1.05" if b" eq " in filters else "lutyuv=y=val"
        for hz, duration, count in ((24, .303, 8), (24, .25, 6), (60, 1., 60)):
            with self.subTest(hz=hz, duration=duration):
                luma = [32 + 2 * i for i in range(count)] + [225, 225]
                source = b"".join(bytes([y]) * 4096 + b"\x80" * 2048 for y in luma)
                base = [ff, "-v", "error", "-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", "64x64",
                        "-framerate", str(hz), "-t", str(duration), "-i", "-", "-vf"]
                # Exercise the actual image-sequence extraction filters but
                # decode raw bytes in memory for sample-exact assertions.
                extract = base + ["fps=" + str(hz), "-start_number", "0", "%08d.png"]
                bounded = temporal_command(extract, duration, hz)[:-3]
                raw = ["-pix_fmt", "yuv420p", "-f", "rawvideo", "-"]
                result = subprocess.run(bounded + raw, input=source, capture_output=True, check=True, timeout=20)
                self.assertEqual(list(result.stdout[::6144]), luma[:count])
                if hz == 60:
                    regular = base + [grade + ",fps=60,scale=64:64", "-r", "60", "-t", "1"] + raw
                    result = subprocess.run(temporal_command(regular, duration, 60), input=source,
                                            capture_output=True, check=True, timeout=20)
                    self.assertEqual(list(result.stdout[::6144]), luma[:count])

    def test_incomplete_mp4_or_audio_only_output_does_not_pass(self):
        with patch("quality_compat.subprocess.run") as probe:
            for result in (b"", b"0\n", b"141\n", b"151\n", b"N/A\n"):
                probe.return_value.stdout = result
                with self.subTest(result=result), self.assertRaises(ValueError):
                    verify_frames("ffprobe", "scratch.mp4", 150)
            probe.return_value.stdout = b"150\n"
            verify_frames("ffprobe", "scratch.mp4", 150)
            self.assertNotIn("-count_frames", probe.call_args.args[0])

    def test_real_flow_retains_last_in_range_pose_and_excludes_next_scene(self):
        import shutil
        import subprocess
        ff = shutil.which("ffmpeg")
        if not ff:
            self.skipTest("FFmpeg not on PATH")
        flow = "minterpolate=fps=120:mi_mode=mci:mc_mode=aobmc:me_mode=bilat:me=epzs"
        # Input contains a bright later scene. The gapped clip retains its
        # final in-range sample for 250 ms, with no new source frames there.
        for vfr, seconds, expected, retained in ((False, .206, 25, 5), (True, .375, 45, 4)):
            with self.subTest(vfr=vfr):
                graph = ("select='not(between(n,4,9))'," if vfr else "") + flow
                cmd = [ff, "-v", "error", "-f", "rawvideo", "-pix_fmt", "yuv420p",
                       "-s", "64x64", "-r", "24", "-i", "-", "-vf", graph,
                       "-r", "120", "-t", str(seconds), "-f", "rawvideo", "-"]
                luma = [32 + 8 * i if i < retained else 220 for i in range(14)]
                source = b"".join(bytes([y])*4096 + b"\x80"*2048 for y in luma)
                result = subprocess.run(temporal_command(cmd, seconds, 120), input=source,
                                        capture_output=True, check=True, timeout=20)
                self.assertEqual(len(result.stdout), 6144 * expected)
                samples = list(result.stdout[::6144])
                self.assertEqual(samples[0], 32)
                self.assertEqual(samples[-1], luma[retained - 1])
                self.assertLessEqual(max(samples), luma[retained - 1])


class RangeTests(unittest.TestCase):
    def setUp(self):
        self.info = worker.engine.MediaInfo(.5, 128, 96, 24, True, "video")
        self.opts = worker.quality.QualitySettings(resolution="Source", fps=60)

    def test_only_complete_native_timeline_masters_keep_the_input_clock(self):
        self.opts.frame_method = "Native / Duplicate"
        self.opts.motion_blur_mode = "Temporal mix"
        self.opts.upscale = "Lanczos"
        self.opts.restoration_model = "Off"
        whole = compat.StreamRange(video_end=.5, pictures=12)

        def count(bounds=whole, **options):
            return compat.export_plan(worker.quality, self.info, self.opts, bounds=bounds,
                                      timeline_master=True, **options).whole_master_frames

        self.assertEqual(count(), 12)
        self.assertEqual(count(sample=True), 0)
        self.assertEqual(compat.export_plan(worker.quality, self.info, self.opts,
                                            bounds=whole).whole_master_frames, 0)
        for bounds in (None, compat.StreamRange(video_end=.5, pictures=8),
                       compat.StreamRange(video_start=.1, video_end=.5, pictures=12),
                       compat.StreamRange(video_end=.5)):
            self.assertEqual(count(bounds), 0)
        with patch.multiple(self.opts, fps=0, motion_blur_mode="Cazy Fluid Motion"):
            self.assertEqual(count(), 0)
        for name, value in (("start", .1), ("duration", .25),
                            ("frame_method", "Optical Flow"), ("frame_method", "RIFE AI")):
            with self.subTest(field=name, value=value), patch.object(self.opts, name, value):
                self.assertEqual(count(), 0)
        self.info.fps = 24000 / 1001
        self.info.duration = .5005
        self.assertEqual(count(compat.StreamRange(video_end=.5005, pictures=12)), 0)

    def test_native_duplicate_indices_on_rational_clocks_and_sparse_inputs(self):
        ff = shutil.which("ffmpeg")
        if not ff:
            self.skipTest("FFmpeg not on PATH")
        # Integral native masters use a frame bound. Direct inputs,
        # including non-integer rates and VFR gaps, keep their trim path.
        for src, den, fps, sparse in ((24, 1, 60, False), (24, 1, 30, False),
                                      (30, 1, 60, False), (60, 1, 24, False),
                                      (120, 1, 60, False), (24000, 1001, 60, False),
                                      (30000, 1001, 60, False), (60000, 1001, 60, False),
                                      (60, 1, 60, True)):
            with self.subTest(src=src, den=den, target=fps, sparse=sparse):
                count = (src + den - 1) // den
                values = list(range(32, 32 + count))
                raw = b"".join(bytes([v])*1024 + b"\x80"*512 for v in values)
                drop = "select='not(between(n,7,12))'," if sparse else ""
                graph = f"{drop}fps={fps},scale=32:32"
                cmd = [ff, "-v", "error", "-f", "rawvideo", "-pix_fmt", "yuv420p",
                       "-s", "32x32", "-framerate", f"{src}/{den}", "-t", "1", "-i", "-",
                       "-vf", graph, "-fps_mode", "cfr", "-r", str(fps), "-f", "rawvideo", "-"]
                whole = count if den == 1 and not sparse else 0
                bounded = temporal_command(cmd, 1., fps, whole_master_frames=whole)
                self.assertIn("trim=end_frame=" if whole else "settb=AVTB", bounded[bounded.index("-vf")+1])
                result = subprocess.run(bounded, input=raw, capture_output=True, check=True, timeout=15)
                keep = [i for i in range(count) if not sparse or not 7 <= i <= 12]
                expected = [values[max(i for i in keep if 2 * i * den * fps < (2*n+1) * src)]
                            for n in range(fps)]
                self.assertEqual(list(result.stdout[::1536]), expected)

    def test_tail_uses_track_end_and_origin_never_average_fps(self):
        video = dict(codec_type="video", start_time="5.0", time_base="1/12288",
                     duration_ts=4096, nb_frames="4")  # VFR, 4 samples over 1/3 second
        audio = dict(codec_type="audio", start_time="4.978", duration=".521333")
        bounds = compat.stream_range({"format": {"start_time": "4.978"}, "streams": [video, audio]}, video)
        self.info.duration = .521333
        plan = compat.export_plan(worker.quality, self.info, self.opts, bounds=bounds)
        self.assertAlmostEqual(bounds.video_end, .022 + 1/3)
        self.assertEqual((plan.frames, plan.held_frames), (31, 10))
        self.assertIn("Holding", plan.notes[0])
        self.opts.start = .40
        with self.assertRaisesRegex(ValueError, "no video sample"):
            compat.export_plan(worker.quality, self.info, self.opts, bounds=bounds)
        self.opts.start = 0.
        for missing in (compat.StreamRange(video_end=.2), compat.StreamRange(audio_end=.521333), None):
            self.assertEqual(compat.export_plan(worker.quality, self.info, self.opts, bounds=missing).held_frames, 0)

    def test_one_frame_and_inactive_interpolation(self):
        self.opts.frame_method = "RIFE AI"
        self.info.fps = 60
        self.info.duration = 1/60
        plan = compat.export_plan(worker.quality, self.info, self.opts)
        self.assertEqual(plan.frames, 1)
        self.assertIn("idle", plan.notes[0])
        self.opts.fps = 120
        with self.assertRaisesRegex(ValueError, "two source frames"):
            compat.export_plan(worker.quality, self.info, self.opts)
        self.opts.frame_method = "Native / Duplicate"
        self.assertEqual(compat.export_plan(worker.quality, self.info, self.opts).frames, 2)
        self.opts.start = float("nan")
        with self.assertRaisesRegex(ValueError, "trim range"):
            compat.export_plan(worker.quality, self.info, self.opts)

    def test_only_unambiguous_covering_packet_gets_preroll(self):
        held = {"pts_time": "5.125", "duration_time": ".291667"}
        bounds = compat.StreamRange(origin=5.)
        with patch.object(compat.subprocess, "run") as run:
            run.return_value.stdout = json.dumps({"packets": [held]})
            self.assertEqual(compat.covering_picture("ffprobe", "clip.mp4", bounds, .19)[0], .125)
            self.assertIn("5.190000%+#2048", run.call_args.args[0])
            for invalid in ([held, held], [], [dict(held, flags="D")], [dict(held, duration_time="N/A")],
                            [dict(held, pts_time="5.416667")]):
                run.return_value.stdout = json.dumps({"packets": invalid})
                self.assertIsNone(compat.covering_picture("ffprobe", "clip.mp4", bounds, .19))
            run.side_effect = subprocess.TimeoutExpired("ffprobe", 10)
            self.assertIsNone(compat.covering_picture("ffprobe", "clip.mp4", bounds, .19))

    def test_temporal_exposure_checked_during_inspection(self):
        self.opts.motion_blur_mode = "Cazy Fluid Motion / RIFE GPU"
        with self.assertRaisesRegex(ValueError, "lower output FPS"):
            compat.export_plan(worker.quality, self.info, self.opts)
        self.info.fps = 12
        self.opts.fps = 0
        self.opts.motion_blur_mode = "Cazy Fluid Motion / Optical Flow"
        self.opts.fluid_shutter = 360
        with self.assertRaisesRegex(ValueError, "16 samples"):
            compat.export_plan(worker.quality, self.info, self.opts)

    def test_rife_v4_count_matches_half_up_policy_without_changing_legacy(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            model = root / "rife-v4.6"
            model.mkdir()
            (model / "flownet.param").touch()
            (model / "flownet.bin").touch()
            shim = SimpleNamespace(_run=lambda *_: None,
                                   _rife_interpolation_command=worker.quality._rife_interpolation_command)
            compat.protect_temporal_exports(shim)
            args = (root / "rife.exe", root / "in", root / "out", 5, 24)
            command, count, _ = shim._rife_interpolation_command(*args, 60)
            self.assertEqual((command[command.index("-n")+1], count), ("13", 13))
            model.rename(root / "rife-v2.3")
            command, count, _ = shim._rife_interpolation_command(*args, 48)
            self.assertNotIn("-n", command)
            self.assertEqual(count, 10)

    def test_portable_recipe_reports_missing_filters_before_slow_passes(self):
        self.opts.encoder = "CPU x264"
        self.opts.saturation, self.opts.denoise = 110, 1
        with patch.object(compat.subprocess, "run") as listing:
            listing.return_value.stdout = " V..... libopenh264 Software\n"
            issue = compat.portable_recipe_issue("ffmpeg", self.opts)
            for expected in ("eq", "hqdn3d", "CPU x264", "Media tools"):
                self.assertIn(expected, issue)
            self.assertNotIn("CPU x264", compat.portable_recipe_issue("ffmpeg", self.opts, still=True))
            listing.return_value.stdout = " T.. eq V->V\n ... hqdn3d V->V\n V..... libx264 Software\n"
            self.assertFalse(compat.portable_recipe_issue("ffmpeg", self.opts))

    def test_still_requires_a_new_pair(self):
        with (tempfile.TemporaryDirectory() as folder, patch.object(worker.engine, "probe", return_value=self.info),
              patch.object(worker.engine, "get_ffmpeg", return_value="ffmpeg"), patch.object(compat.subprocess, "run")):
            for name in ("original.png", "enhanced.png"):
                (Path(folder) / name).write_bytes(b"old preview")
            with self.assertRaisesRegex(ValueError, "no complete video sample"):
                compat.compare_stills(worker.quality, "input.mp4", 0, self.opts, folder, compat.StreamRange())
            self.assertEqual((Path(folder) / "original.png").read_bytes(), b"old preview")


@unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"), "FFmpeg and FFprobe required")
class RealSelectionTests(unittest.TestCase):
    """Exercise actual packet timing, filter output, MP4 tables and decoded samples."""
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.ff = shutil.which("ffmpeg")
        self.fp = shutil.which("ffprobe")
        self.opts = worker.quality.QualitySettings(resolution="Source", fps=60)

    def ffmpeg(self, *args, data=None):
        return subprocess.run([self.ff, "-loglevel", "error", "-filter_threads", "1", *args], input=data,
                              check=True, capture_output=True, timeout=20,
                              creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0)).stdout

    def source(self, name, pictures, rate=24, filters=()):
        path = self.root / name
        raw = b"".join(bytes([32 + 6*i]) * 4096 + b"\x80" * 2048 for i in range(pictures))
        self.ffmpeg("-f", "rawvideo", "-s", "64x64", "-pix_fmt", "yuv420p", "-framerate", str(rate),
                    "-i", "-", *filters, "-c:v", "mpeg4", "-q:v", "1", "-threads", "1", str(path), data=raw)
        return path

    def render(self, source, start, duration, grade=""):
        self.opts.start, self.opts.duration = start, duration
        info = worker.engine.probe(str(source))
        bounds = compat.require_sdr_input(self.fp, source)
        plan = compat.export_plan(worker.quality, info, self.opts, False, bounds, source)
        output = self.root / "out.mp4"
        # The vendored engine serializes -ss and both -t values with five decimal places.
        encode = [self.ff, "-v", "error", "-y", "-ss", f"{start:.5f}", "-t", f"{plan.duration:.5f}", "-i", str(source),
                  "-vf", grade+"fps=60,scale=64:64", "-map", "0:v:0", "-map", "0:a:0?", "-r", "60",
                  "-fps_mode", "cfr", "-c:v", "mpeg4", "-q:v", "1", "-threads", "1", "-c:a", "aac",
                  "-t", f"{plan.duration:.5f}", str(output)]
        cmd = compat.temporal_command(encode, plan.duration, plan.fps, plan.held_frames, plan.preroll)
        self.ffmpeg(*cmd[1:])
        compat.verify_frames(self.fp, output, plan.frames)
        decoded = self.ffmpeg("-i", str(output), "-map", "0:v:0", "-pix_fmt", "yuv420p", "-f", "rawvideo", "-")
        return list(decoded[::6144])

    def test_trim_within_and_across_a_vfr_hold(self):
        source = self.source("held.mp4", 30, filters=("-vf", "select='not(between(n,4,9))'", "-fps_mode", "vfr"))
        # Picture 3 covers [125,416.667) ms. A precise demuxer seek to
        # 190 ms used to replace it with picture 10 outside the trim.
        self.assertEqual(self.render(source, .19, .12), [50] * 7)
        crossing = self.render(source, .19, .5)
        self.assertEqual((len(crossing), crossing[:14], crossing[14]), (30, [50] * 14, 92))
        self.assertEqual(self.render(source, 1.240, .01), [206])

    def test_real_single_frame_and_verified_audio_tail(self):
        still = self.source("single.mp4", 1, rate=60)
        self.assertEqual(self.render(still, 0, 0), [32])
        source = self.source("tail.mp4", 8, filters=("-f", "lavfi", "-i", "anullsrc=r=48000:cl=stereo:d=0.5"))
        for grade in ("", "lutyuv=y=val,"):
            frames = self.render(source, 0, 0, grade)
            self.assertEqual((len(frames), frames[-11:]), (30, [74] * 11))
        with self.assertRaisesRegex(ValueError, "no video sample"):
            self.render(source, .4, .08)

    def test_exact_half_frame_cuts_and_bounded_preroll(self):
        source = self.source("rate.mp4", 30)
        for n, expected in ((5, 13), (11, 28), (17, 43), (23, 58)):
            self.assertEqual(len(self.render(source, 0, n/24)), expected)
        # Next picture appears six milliseconds later and must not replace
        # the first picture just because that is less than half a tick.
        self.assertEqual(self.render(source, .035, .2)[0], 32)


class TimelinePresetTests(unittest.TestCase):
    def test_defaults_match_probed_master_at_every_supported_project_rate(self):
        for fps in range(1, 241):
            defaults = worker.timeline_presets(fps)
            self.assertEqual(set(defaults), set(worker.quality.PRESETS))
            # A future change to a size-, duration- or audio-dependent default
            # must update the metadata contract before this shortcut is used.
            for w, h, audio in ((720, 1280, False), (2560, 1440, True)):
                info = worker.engine.MediaInfo(12.5, w, h, float(fps), audio, "video")
                for name, recipe in defaults.items():
                    expected = worker.quality.suggested_settings(info, name)
                    self.assertEqual(recipe, worker.quality.encode_settings(expected))
                    self.assertEqual(worker.quality.output_specs(info, worker.quality.decode_settings(recipe)),
                                     worker.quality.output_specs(info, expected))

    def test_invalid_project_rates_do_not_fabricate_defaults(self):
        for rate in (None, -1, 0, 241, True, "60", 29.97, float("inf")):
            with self.subTest(fps=rate), self.assertRaises(ValueError):
                worker.timeline_presets(rate)

    def test_worker_needs_no_source_or_media_tools_for_timeline_defaults(self):
        with tempfile.TemporaryDirectory() as folder:
            job = Path(folder) / "recipe.json"
            job.write_text(json.dumps({"mode": "timelinePresets", "fps": 60}), encoding="utf-8")
            stream = io.StringIO()
            with (patch.object(sys, "argv", ["worker", str(job)]), patch.object(sys, "stdout", stream),
                  patch.object(worker.engine, "probe", side_effect=AssertionError("unexpected media probe")),
                  patch.object(worker.quality, "render_quality", side_effect=AssertionError("unexpected render"))):
                worker.main()
            self.assertEqual(json.loads(stream.getvalue()), dict(event="timelinePresets", fps=60,
                                                                 defaults=worker.timeline_presets(60)))
            self.assertEqual(list(Path(folder).iterdir()), [job])


class MediaToolTests(unittest.TestCase):
    """Offline transaction tests. Synthetic archives are never executed."""

    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name).resolve()
        self.tools = worker.install_ai_addons
        self.license = self.root / "GPL-3.0.txt"
        self.license.write_bytes(b"fixture license")
        self.target = self.root / "Dependencies" / "QualityLab" / self.tools._MEDIA_NAME
        self.target.parent.mkdir(parents=True)
        self.cancel = threading.Event()
        self.payload = b"synthetic test bytes"
        data = io.BytesIO()
        with zipfile.ZipFile(data, "w") as archive:
            archive.writestr("imageio_ffmpeg/binaries/" + self.tools._MEDIA_NAME, self.payload)
            archive.writestr("imageio_ffmpeg-0.6.0.dist-info/LICENSE", b"wrapper test")
        self.package = data.getvalue()
        self.progress = []
        for item in (
            patch.object(sys, "platform", "win32"),
            patch.object(worker.quality, "_LEGACY_FFMPEG_WHEEL_SHA256", hashlib.sha256(self.package).hexdigest()),
            patch.multiple(self.tools, _MEDIA_SIZE=len(self.payload), _WHEEL_SIZE=len(self.package),
                           _MEDIA_SHA256=hashlib.sha256(self.payload).hexdigest(),
                           _GPL_SHA256=hashlib.sha256(self.license.read_bytes()).hexdigest()),
        ):
            item.start()
            self.addCleanup(item.stop)
        network = patch("urllib.request.build_opener")
        self.network = network.start()
        self.addCleanup(network.stop)
        self.network.return_value.open.side_effect = self.open_package

    def open_package(self, url, timeout):
        self.assertEqual(url, worker.quality._LEGACY_FFMPEG_WHEEL_URL)
        stream = io.BytesIO(self.package)
        stream.status = 200
        stream.geturl = lambda: url
        return stream

    def install(self):
        return self.tools.install_media_tools(self.root, self.license, self.cancel, lambda _: None, self.progress.append)

    def test_setup_requires_consent_and_no_implicit_nvenc_download(self):
        job = self.root / "job.json"
        job.write_text(json.dumps(dict(mode="setup", output="FFmpeg", primary=str(self.root),
            scratch=str(self.root), privateState=str(self.root), ffmpeg="", ffprobe="")), encoding="utf-8")
        with (patch.object(sys, "argv", ["worker", str(job)]), patch.object(sys, "stdin", io.StringIO()),
              patch.object(tempfile, "tempdir", str(self.root)), patch.dict(os.environ),
              patch.object(worker.engine, "get_ffmpeg"), patch.object(worker.engine, "get_ffprobe"),
              patch.object(worker.quality, "_ensure_legacy_ffmpeg")):
            with self.assertRaisesRegex(ValueError, "Confirm"):
                worker.main()
            with self.assertRaisesRegex(RuntimeError, "Advanced"):
                worker.quality._ensure_legacy_ffmpeg()
        self.network.assert_not_called()

    def test_verified_repair_notice_and_offline_reuse(self):
        self.target.write_bytes(b"damaged copy")
        self.install()
        self.assertTrue(self.tools.verified_media_tool(self.target))
        self.assertEqual(self.progress[-1], 100)
        previous, = self.target.parent.glob("*.backup-*")
        self.assertEqual(previous.read_bytes(), b"damaged copy")
        notice = self.target.with_suffix(".NOTICE.txt").read_bytes()
        for required in (self.license.read_bytes(), b"wrapper test", b"ffmpeg.org",
                         self.tools._MEDIA_SHA256.encode(), worker.quality._LEGACY_FFMPEG_WHEEL_SHA256.encode()):
            self.assertIn(required, notice)
        with self.assertRaisesRegex(RuntimeError, "redirect"):
            self.network.call_args.args[0]().redirect_request()
        self.install()
        self.network.assert_called_once()

    def test_refuse_wrong_origin_license_or_low_space_before_network(self):
        with patch.object(worker.quality, "_LEGACY_FFMPEG_WHEEL_URL", "https://files.pythonhosted.org.invalid/"):
            with self.assertRaisesRegex(ValueError, "location"):
                self.install()
        with patch("shutil.disk_usage", return_value=SimpleNamespace(free=100)):
            with self.assertRaisesRegex(OSError, "Free"):
                self.install()
        self.license.write_bytes(b"tampered")
        with self.assertRaisesRegex(ValueError, "license"):
            self.install()
        self.network.assert_not_called()

    def test_corruption_cancellation_and_failed_publication_keep_previous_copy(self):
        self.target.write_bytes(b"previous")
        with patch.object(worker.quality, "_LEGACY_FFMPEG_WHEEL_SHA256", "bad"):
            with self.assertRaisesRegex(RuntimeError, "package checksum"):
                self.install()
        with patch.object(self.tools, "_MEDIA_SHA256", "bad"):
            with self.assertRaisesRegex(RuntimeError, "executable checksum"):
                self.install()
        rename = Path.rename

        def deny_publication(source, target):
            if target == self.target and source.name == self.target.name:
                raise PermissionError("fixture locked")
            return rename(source, target)

        with patch.object(Path, "rename", deny_publication), self.assertRaises(PermissionError):
            self.install()
        with self.assertRaisesRegex(RuntimeError, "cancel"):
            self.tools.install_media_tools(self.root, self.license, self.cancel, lambda _: None, lambda _: self.cancel.set())
        self.assertEqual(self.target.read_bytes(), b"previous")
        self.assertEqual(list(self.target.parent.iterdir()), [self.target])


class MotionTests(unittest.TestCase):
    def test_presets_and_valid_fluid_are_unchanged(self):
        for preset in worker.quality.PRESETS:
            info = worker.engine.MediaInfo(fps=30)
            recipe = worker.quality.encode_settings(worker.quality.suggested_settings(info, preset))
            original = recipe.copy()
            self.assertFalse(normalize_motion(recipe))
            self.assertEqual(recipe, original)
        for suffix in ("", " / Optical Flow", " / RIFE GPU"):
            recipe = dict(frame_method="Native / Duplicate", upscale="Lanczos",
                          motion_blur_mode="Cazy Fluid Motion" + suffix)
            self.assertFalse(normalize_motion(recipe))

    def test_last_edited_setting_takes_priority(self):
        for change in (None, "frame_method", "upscale", "motion_blur_mode"):
            recipe = dict(preset="Ultra", fps=60, quality="Maximum", frame_method="RIFE AI",
                          upscale="Real-ESRGAN Anime", motion_blur_mode="Cazy Fluid Motion / RIFE GPU")
            wanted = recipe.copy()
            if change == "motion_blur_mode":
                wanted.update(frame_method="Native / Duplicate", upscale="Lanczos")
            else:
                wanted.update(motion_blur_mode="Temporal mix")
            self.assertTrue(normalize_motion(recipe, change))
            self.assertEqual(recipe, wanted)
            self.assertFalse(normalize_motion(recipe, change))


class DeliveryTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name).resolve()
        self.source = self.root / "input.mp4"
        self.source.write_bytes(b"source")
        self.target = self.root / "new folder" / "nested" / "result.mp4"
        self.cancel = threading.Event()

    def test_missing_folder_and_recreation_at_delivery(self):
        target = worker.prepare_destination(self.source, self.target)
        self.assertEqual(list(target.parent.iterdir()), [])
        target.parent.rmdir()
        worker.publish(self.source, target, self.cancel)
        self.assertEqual(target.read_bytes(), self.source.read_bytes())
        self.assertEqual(list(target.parent.iterdir()), [target])

    def test_blocked_destination_and_source_alias(self):
        for target in (self.root, self.source, self.source / "subdir" / "file.mp4", ""):
            with self.subTest(target=target), self.assertRaises(ValueError):
                worker.prepare_destination(self.source, target)
        self.assertEqual(self.source.read_bytes(), b"source")
        alias = self.root / "alias.mp4"
        os.link(self.source, alias)
        with self.assertRaisesRegex(ValueError, "different"):
            worker.prepare_destination(self.source, alias)

    def test_cancellation_or_replace_failure_preserves_old_file(self):
        self.target.parent.mkdir(parents=True)
        self.target.write_bytes(b"old edit")
        worker.prepare_destination(self.source, self.target)
        self.cancel.set()
        with self.assertRaisesRegex(RuntimeError, "cancelled"):
            worker.publish(self.source, self.target, self.cancel)
        self.cancel.clear()
        with patch.object(os, "replace", side_effect=PermissionError("locked")):
            with self.assertRaises(PermissionError):
                worker.publish(self.source, self.target, self.cancel)
        self.assertEqual(self.target.read_bytes(), b"old edit")
        self.assertEqual(list(self.target.parent.iterdir()), [self.target])

    def test_delivery_late_lock_and_secondary_recovery(self):
        self.target.parent.mkdir(parents=True)
        self.target.write_bytes(b"old edit")
        finished = self.root / "private.mp4"
        recovery = self.root / "other exports"
        original = os.replace

        def lock_destination(source, target):
            if Path(target) == self.target:
                raise PermissionError("locked")
            return original(source, target)

        with patch.object(os, "replace", side_effect=lock_destination):
            for i in (1, 2):
                finished.write_bytes(b"new edit")
                with self.assertRaisesRegex(RuntimeError, "saved separately"):
                    compat.deliver_completed(finished, self.target, self.cancel, recovery)
                copies = list(self.target.parent.glob("Quality-Recovered-*.mp4"))
                self.assertEqual(len(copies), i)
                self.assertTrue(all(path.read_bytes() == b"new edit" for path in copies))
                self.assertEqual(self.target.read_bytes(), b"old edit")
        finished.write_bytes(b"other")
        with self.assertRaisesRegex(RuntimeError, "saved separately"):
            compat.deliver_completed(finished, self.source / "lost-folder.mp4", self.cancel, recovery)
        self.assertEqual(next(recovery.iterdir()).read_bytes(), b"other")
        self.assertEqual(self.source.read_bytes(), b"source")

    def test_no_recovery_on_empty_or_cancelled_export(self):
        self.target.parent.mkdir(parents=True)
        self.target.write_bytes(b"old edit")
        empty = self.root / "empty.mp4"
        empty.touch()
        with self.assertRaisesRegex(ValueError, "empty"):
            compat.deliver_completed(empty, self.target, self.cancel)
        with patch.object(self.cancel, "is_set", side_effect=(False, True)):
            with self.assertRaisesRegex(RuntimeError, "cancelled"):
                worker.publish(self.source, self.target, self.cancel)
        self.assertEqual(list(self.target.parent.iterdir()), [self.target])
        self.assertEqual(self.target.read_bytes(), b"old edit")
        self.assertNotIn("Complete", compat.pending_stage("Complete"))
        self.assertNotIn("completed", compat.pending_stage("Quality export completed: stage.mp4"))

    def test_competing_writer_is_preserved_even_if_file_did_not_exist(self):
        self.target.parent.mkdir(parents=True)
        for update in (b"another export", b"another export version two"):
            previous = compat.destination_snapshot(self.target)
            self.target.write_bytes(update)
            private = self.root / "private.mp4"
            private.write_bytes(b"finished")
            with self.assertRaises(compat.RecoveredExport) as saved:
                compat.deliver_completed(private, self.target, self.cancel, expected=previous)
            self.assertEqual(saved.exception.path.read_bytes(), b"finished")
            self.assertEqual(self.target.read_bytes(), update)

    def test_timeline_sample_is_a_snapshot_and_keeps_every_source_guarded(self):
        clips = [worker.engine.Clip(str(self.source), "video", start=.5, end=8., speed=2.),
                 worker.engine.Clip(str(self.target), "video")]
        project = worker.engine.Project(clips=clips, music_path=str(self.root / "sound.mp4"))
        snapshot, sources = compat.snapshot_project(project, True)
        self.assertEqual((len(snapshot.clips), snapshot.clips[0].end, snapshot.duration), (1, 6.5, 3.))
        self.assertEqual((len(project.clips), project.clips[0].end), (2, 8.))
        for source in (self.target, project.music_path):
            with self.assertRaisesRegex(ValueError, "different"):
                compat.prepare_destination(None, source, other_sources=sources)

    def test_timeline_source_and_unwritable_output(self):
        with self.assertRaisesRegex(ValueError, "different"):
            worker.prepare_destination(None, self.source, other_sources=[self.source])
        with patch.object(os, "access", return_value=False), self.assertRaisesRegex(ValueError, "writable"):
            worker.prepare_destination(None, self.source)
        self.assertEqual(self.source.read_bytes(), b"source")

    def run_job(self, mode, output, render, legacy=None, **settings):
        job = self.root / "job.json"
        recipe = dict(fps=60, resolution="Source", frame_method="RIFE AI",
                      motion_blur_mode="Cazy Fluid Motion / RIFE GPU", **settings)
        job.write_text(json.dumps(dict(
            mode=mode, primary=str(self.root), scratch=str(self.root), privateState=str(self.root),
            source=str(self.source), output=str(output), ffmpeg="ffmpeg", ffprobe="ffprobe",
            preset="Ultra", settings=recipe, legacyFFmpeg=legacy)), encoding="utf-8")
        info = worker.engine.MediaInfo(width=1920, height=1080, fps=30, duration=1, kind="video")
        stream = io.StringIO()
        with (patch.object(sys, "argv", ["worker", str(job)]), patch.object(sys, "stdout", stream),
              patch.object(sys, "stdin", io.StringIO()), patch.dict(os.environ),
              patch.object(tempfile, "tempdir", str(self.root)),
              patch.object(worker.engine, "get_ffmpeg"), patch.object(worker.engine, "get_ffprobe"),
              patch.object(worker.engine, "probe", return_value=info),
              patch.object(worker.quality, "_legacy_ffmpeg_cache_path"),
              patch.object(worker, "require_sdr_input") as verify_source,
              patch.object(worker, "portable_recipe_issue", return_value=""),
              patch.object(worker.quality, "render_quality", render)):
            worker.main()
            if mode in ("inspect", "compare", "render"):
                verify_source.assert_called_once_with("ffprobe", self.source.resolve())
        return [json.loads(line) for line in stream.getvalue().splitlines()]

    def test_worker_normalizes_inspector_and_render_before_encoding(self):
        events = self.run_job("inspect", self.target, None)
        for value in ("Temporal mix", "60 FPS", "RIFE AI"):
            self.assertIn(value, events[-1]["text"])
        self.assertFalse(self.target.parent.exists())

        def render(src, intermediate, opts, **kwargs):
            self.assertTrue(self.target.parent.is_dir())
            self.assertFalse(self.target.exists())
            self.assertEqual((opts.motion_blur_mode, opts.frame_method, opts.fps, opts.quality),
                             ("Temporal mix", "RIFE AI", 60, "Maximum"))
            Path(intermediate).write_bytes(b"finished")

        events = self.run_job("render", self.target, render, encoder="CPU x264")
        self.assertEqual(events[-1]["event"], "complete")
        self.assertEqual(self.target.read_bytes(), b"finished")

    def test_verified_grade_filters_are_selected_even_with_hardware_encoding(self):
        tool = str(self.root / "verified.exe")

        def render(src, intermediate, opts, **kwargs):
            self.assertEqual(worker.engine.get_ffmpeg(), tool)
            self.assertEqual(opts.encoder, "HEVC / NVIDIA NVENC")
            Path(intermediate).write_bytes(b"finished")

        with patch.object(worker.install_ai_addons, "verified_media_tool", return_value=True) as verify:
            self.run_job("render", self.target, render, legacy=tool, encoder="HEVC / NVIDIA NVENC")
            verify.assert_called_once_with(tool)
        with self.assertRaisesRegex(RuntimeError, "verification failed"):
            self.run_job("render", self.target, self.fail, legacy=tool, encoder="HEVC / NVIDIA NVENC")

    def test_failed_preflight_never_calls_renderer(self):
        with self.assertRaisesRegex(ValueError, "export folder"):
            self.run_job("render", self.source / "output.mp4", self.fail, encoder="CPU x264")


class StudioRuntimeTests(unittest.TestCase):
    def test_prefer_current_runtime_and_validate_managed_fallback(self):
        with (tempfile.TemporaryDirectory() as folder,
              patch.object(launcher.importlib.util, "find_spec") as spec,
              patch.object(launcher.subprocess, "run") as check):
            self.assertIsNone(launcher.analysis_interpreter(folder))
            check.assert_not_called()
            spec.side_effect = lambda name: None if name == "cv2" else True
            self.assertIsNone(launcher.analysis_interpreter(folder))
            env = Path(folder) / "Dependencies/QualityLab/RealBasicVSRPython"
            runtime = env / "Scripts/python.exe"
            runtime.parent.mkdir(parents=True)
            runtime.touch()
            (env / "pyvenv.cfg").touch()
            check.return_value.returncode = 1
            self.assertIsNone(launcher.analysis_interpreter(folder))
            check.return_value.returncode = 0
            self.assertEqual(launcher.analysis_interpreter(folder), runtime)
            self.assertIn("-I", check.call_args.args[0])
            self.assertIn("cv2", check.call_args.args[0][-1])

    def test_studio_tools_uses_verified_local_media_without_download(self):
        with (tempfile.TemporaryDirectory() as folder, patch.object(worker.engine, "get_ffmpeg"),
              patch.object(worker.engine, "get_ffprobe"), patch.object(worker.quality, "_ensure_legacy_ffmpeg"),
              patch.object(worker.quality, "_legacy_ffmpeg_cache_path"),
              patch.object(worker.install_ai_addons, "verified_media_tool", return_value=False) as verify):
            args = SimpleNamespace(primary=folder, state=folder, ffmpeg="base", ffprobe="probe")
            launcher.configure_local_media(args, Path(folder))
            self.assertEqual(worker.engine.get_ffmpeg(), "base")
            with self.assertRaisesRegex(RuntimeError, "Media tools"):
                worker.quality._ensure_legacy_ffmpeg()
            verify.return_value = True
            launcher.configure_local_media(args, Path(folder))
            self.assertEqual(Path(worker.engine.get_ffmpeg()).parent, Path(folder) / "Dependencies/QualityLab")
            self.assertEqual(worker.quality._ensure_legacy_ffmpeg(), worker.engine.get_ffmpeg())


if __name__ == "__main__":
    unittest.main()
