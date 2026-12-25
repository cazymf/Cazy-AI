"""Quality Lab regression cases that run without Qt, a GPU or media tools."""
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools" / "quality-lab"), str(ROOT / "third_party" / "cazy-studio-quality")]

import quality_worker as worker
from quality_compat import normalize_motion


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

    def run_job(self, mode, output, render, **settings):
        job = self.root / "job.json"
        recipe = dict(fps=60, resolution="Source", frame_method="RIFE AI",
                      motion_blur_mode="Cazy Fluid Motion / RIFE GPU", **settings)
        job.write_text(json.dumps(dict(
            mode=mode, primary=str(self.root), scratch=str(self.root), privateState=str(self.root),
            source=str(self.source), output=str(output), ffmpeg="ffmpeg", ffprobe="ffprobe",
            preset="Ultra", settings=recipe)), encoding="utf-8")
        info = worker.engine.MediaInfo(width=1920, height=1080, fps=30, duration=1, kind="video")
        stream = io.StringIO()
        with (patch.object(sys, "argv", ["worker", str(job)]), patch.object(sys, "stdout", stream),
              patch.object(sys, "stdin", io.StringIO()), patch.dict(os.environ),
              patch.object(tempfile, "tempdir", str(self.root)),
              patch.object(worker.engine, "get_ffmpeg"), patch.object(worker.engine, "get_ffprobe"),
              patch.object(worker.engine, "probe", return_value=info),
              patch.object(worker.quality, "render_quality", render)):
            worker.main()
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

    def test_failed_preflight_never_calls_renderer(self):
        with self.assertRaisesRegex(ValueError, "export folder"):
            self.run_job("render", self.source / "output.mp4", self.fail, encoder="CPU x264")


if __name__ == "__main__":
    unittest.main()
