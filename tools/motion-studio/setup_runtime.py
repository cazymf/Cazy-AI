import hashlib
from pathlib import Path
import subprocess
import sys
import urllib.request
import venv

URL = "https://storage.googleapis.com/mediapipe-models/pose_landmarker/pose_landmarker_heavy/float16/1/pose_landmarker_heavy.task"
SHA256 = "64437af838a65d18e5ba7a0d39b465540069bc8aae8308de3e318aad31fcbc7b"

root = Path(sys.argv[1])
root.mkdir(parents=True, exist_ok=True)
env = root / "python"
model = root / "pose.task"
if sys.version_info[:2] != (3, 11):
    raise RuntimeError("Install 64-bit Python 3.11 with the Windows Python launcher.")
if not (env / "Scripts" / "python.exe").exists():
    venv.EnvBuilder(with_pip=True).create(env)
subprocess.run([str(env / "Scripts" / "python.exe"), "-m", "pip", "install",
                "-r", str(Path(__file__).with_name("requirements.txt"))], check=True)
if not model.is_file() or hashlib.sha256(model.read_bytes()).hexdigest() != SHA256:
    print("Downloading the Google pose model", flush=True)
    with urllib.request.urlopen(URL, timeout=90) as response:
        data = response.read(32 * 1024 * 1024)
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise RuntimeError("Pose model checksum did not match.")
    temporary = model.with_suffix(".download")
    temporary.write_bytes(data)
    temporary.replace(model)
(root / "ready-v1").touch()
