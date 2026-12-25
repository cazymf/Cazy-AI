"""Compare the Cazy AI worker with the original pinned Studio renderer."""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
from contextlib import contextmanager
from decimal import Decimal, ROUND_HALF_UP
from unittest.mock import patch

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
for name in ("studio", "source", "work", "ffmpeg", "ffprobe"):
    parser.add_argument(name, type=lambda value: Path(value).resolve())
parser.add_argument("--start", type=float, default=24)
parser.add_argument("--duration", type=float, default=1.5)
parser.add_argument("--preset", action="append")
parser.add_argument("--sample-gpu", action="store_true")
arguments = parser.parse_args()
studio, source, work, ffmpeg, ffprobe = (getattr(arguments, name) for name in ("studio", "source", "work", "ffmpeg", "ffprobe"))
work.mkdir(parents=True, exist_ok=True)
bridge = work / "worker"
bridge.mkdir(exist_ok=True)
for name in ("engine.py", "quality_engine.py"):
    original = studio / "source" / name
    vendored = root / "third_party" / "cazy-studio-quality" / name
    # Git checkouts may use different line endings.
    assert original.read_text(encoding="utf-8") == vendored.read_text(encoding="utf-8"), name
    shutil.copyfile(vendored, bridge / name)
for name in ("quality_worker.py", "quality_compat.py", "install_ai_addons.py"):
    shutil.copyfile(root / "tools" / "quality-lab" / name, bridge / name)

sys.path.insert(0, str(studio / "source"))
sys.path.insert(1, str(bridge))
import engine
import quality_engine as quality

engine.get_ffmpeg = lambda: str(ffmpeg)
engine.get_ffprobe = lambda: str(ffprobe)
source_hash = hashlib.file_digest(source.open("rb"), "sha256").hexdigest()
os.environ["LOCALAPPDATA"] = str(work / "state")
info = engine.probe(str(source))


def decoded(path):
    command = [str(ffmpeg), "-v", "error", "-i", str(path), "-map", "0:v:0", "-f", "framemd5", "-"]
    data = subprocess.check_output(command)
    return hashlib.sha256(data).hexdigest(), len([line for line in data.splitlines() if not line.startswith(b"#")])


def metrics(path):
    raw = subprocess.check_output([str(ffprobe), "-v", "error", "-select_streams", "v:0",
        "-show_entries", "stream=codec_name,width,height,avg_frame_rate:stream_tags=encoder",
        "-of", "json", str(path)])
    return json.loads(raw)["streams"][0]

@contextmanager
def gpu_samples(path):
    if not arguments.sample_gpu:
        yield
        return
    with path.open("w", encoding="utf-8") as log:
        monitor = subprocess.Popen(["nvidia-smi", "--id=0", "--query-gpu=utilization.gpu,utilization.encoder",
            "--format=csv,noheader,nounits", "--loop-ms=200"], stdout=log)
        try:
            yield
        finally:
            monitor.terminate()
            monitor.wait()
    with path.open(encoding="utf-8") as log:
        values = [tuple(map(int, row)) for row in csv.reader(log)
                  if len(row) == 2 and all(value.strip().isdigit() for value in row)]
    if values:
        gpu, encoder = zip(*values)
        print(f"{path.stem}: {len(values)} system-wide samples, peak GPU {max(gpu)}%, peak encoder {max(encoder)}%",
              flush=True)

for label, opts in [
    *[(preset, quality.suggested_settings(info, preset)) for preset in quality.PRESETS],
    ("Fluid Motion", quality.QualitySettings(motion_blur_mode="Cazy Fluid Motion")),
]:
    if arguments.preset and label not in arguments.preset:
        continue
    opts.start = arguments.start
    opts.duration = arguments.duration
    opts.scratch_dir = str(work)
    left = work / f"studio-{label}.mp4"
    right = work / f"cazy-ai-{label}.mp4"
    with gpu_samples(work / f"studio-{label}-gpu.csv"):
        start = time.monotonic()
        quality.render_quality(str(source), str(left), opts, status=lambda message: print(f"{label} Studio: {message}", flush=True))
        baseline_time = time.monotonic() - start
    job = {"mode": "render", "source": str(source), "output": str(right), "preset": opts.preset,
           "settings": {**quality.encode_settings(opts), "start": opts.start, "duration": opts.duration}, "scratch": str(work), "primary": str(work),
           "privateState": str(work / "state"), "ffmpeg": str(ffmpeg), "ffprobe": str(ffprobe)}
    request = work / "job.json"
    request.write_text(json.dumps(job), encoding="utf-8")
    with gpu_samples(work / f"cazy-ai-{label}-gpu.csv"):
        start = time.monotonic()
        result = subprocess.run([sys.executable, "-B", str(bridge / "quality_worker.py"), str(request)],
                                capture_output=True, text=True, check=False)
        elapsed = time.monotonic() - start
    if result.returncode:
        raise RuntimeError(result.stdout + result.stderr)
    events = [json.loads(line) for line in result.stdout.splitlines()]
    if not any(event.get("elapsed") and event["event"] == "progress" for event in events):
        raise RuntimeError(f"{label}: the worker did not report timed progress.")
    if not events or events[-1]["event"] != "complete" or not events[-1].get("elapsed"):
        raise RuntimeError(f"{label}: the worker did not report completion time.")
    first, second = decoded(left), decoded(right)
    reference = left
    if opts.frame_method == "Optical Flow" and opts.fps > info.fps + .4:
        # Pinned Studio loses minterpolate's tail. Keep that unmodified run
        # as the baseline, but compare *every* decoded output frame against
        # a second Studio render with one full second of safe lookahead.
        duration = min(opts.duration or info.duration, info.duration - opts.start)
        expected = int((Decimal(str(duration)) * opts.fps).to_integral_value(rounding=ROUND_HALF_UP))
        if second[1] != expected:
            raise RuntimeError(f"{label}: expected {expected} frames, decoded {second[1]}.")
        reference = work / f"studio-bounded-{label}.mp4"
        original = quality._filter_chain

        def with_context(*args, **kwargs):
            filters = original(*args, **kwargs)
            return [f"trim=end={duration:.5f}", "tpad=stop_mode=clone:stop_duration=1",
                    *filters, f"fps={opts.fps}:start_time=0", f"trim=end_frame={expected}"]

        print(f"{label}: pinned Studio decoded {first[1]}/{expected}. Checking bounded reference.", flush=True)
        with patch.object(quality, "_filter_chain", with_context):
            quality.render_quality(str(source), str(reference), opts)
        first = decoded(reference)
    if first != second or metrics(reference) != metrics(right):
        raise RuntimeError(f"{label}: output differs from the pinned Studio processing.")
    print(f"{label}: identical decoded frames to {reference.name} ({first[1]}); {metrics(right)}; "
          f"{left.stat().st_size}/{right.stat().st_size} bytes; Studio {baseline_time:.2f}s / Cazy AI {elapsed:.2f}s",
          flush=True)

assert source_hash == hashlib.file_digest(source.open("rb"), "sha256").hexdigest()
