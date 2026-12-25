"""Quality Lab regression cases that run without Qt, a GPU or media tools."""
import hashlib
import io
import json
import os
from pathlib import Path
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


if __name__ == "__main__":
    unittest.main()
