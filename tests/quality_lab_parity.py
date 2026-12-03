"""Compare the Cazy AI worker with the original pinned Studio renderer."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

root = Path(__file__).resolve().parents[1]
studio, source, work, ffmpeg, ffprobe = map(lambda value: Path(value).resolve(), sys.argv[1:])
work.mkdir(parents=True, exist_ok=True)
bridge = work / "worker"
bridge.mkdir(exist_ok=True)
for name in ("engine.py", "quality_engine.py"):
    original = studio / "source" / name
    vendored = root / "third_party" / "cazy-studio-quality" / name
    # Git checkouts may use different line endings.
    assert original.read_text(encoding="utf-8") == vendored.read_text(encoding="utf-8"), name
    shutil.copyfile(vendored, bridge / name)
for name in ("quality_worker.py", "install_ai_addons.py"):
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


for label, opts in [
    *[(preset, quality.suggested_settings(info, preset)) for preset in quality.PRESETS],
    ("Fluid Motion", quality.QualitySettings(motion_blur_mode="Cazy Fluid Motion")),
]:
    opts.start = 24
    opts.duration = 1.5
    opts.scratch_dir = str(work)
    left = work / f"studio-{label}.mp4"
    right = work / f"cazy-ai-{label}.mp4"
    start = time.monotonic()
    quality.render_quality(str(source), str(left), opts, status=lambda message: print(f"{label} Studio: {message}", flush=True))
    baseline_time = time.monotonic() - start
    job = {"mode": "render", "source": str(source), "output": str(right), "preset": opts.preset,
           "settings": {**quality.encode_settings(opts), "start": opts.start, "duration": opts.duration}, "scratch": str(work), "primary": str(work),
           "privateState": str(work / "state"), "ffmpeg": str(ffmpeg), "ffprobe": str(ffprobe)}
    request = work / "job.json"
    request.write_text(json.dumps(job), encoding="utf-8")
    start = time.monotonic()
    result = subprocess.run([sys.executable, "-B", str(bridge / "quality_worker.py"), str(request)],
                            capture_output=True, text=True, check=False)
    elapsed = time.monotonic() - start
    if result.returncode:
        raise RuntimeError(result.stdout + result.stderr)
    first, second = decoded(left), decoded(right)
    if first != second or metrics(left) != metrics(right):
        raise RuntimeError(f"{label}: output differs from the pinned Studio processing.")
    print(f"{label}: identical decoded frames ({first[1]}); {metrics(right)}; "
          f"{left.stat().st_size}/{right.stat().st_size} bytes; Studio {baseline_time:.2f}s / Cazy AI {elapsed:.2f}s",
          flush=True)

assert source_hash == hashlib.file_digest(source.open("rb"), "sha256").hexdigest()
