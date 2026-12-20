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

# Keep body-only capture working even if an optional download is interrupted.
assets = {
    "face.task": ("https://storage.googleapis.com/mediapipe-models/face_landmarker/face_landmarker/float16/1/face_landmarker.task",
                  "64184e229b263107bc2b804c6625db1341ff2bb731874b0bcc2fe6544e0bc9ff"),
    "hand.task": ("https://storage.googleapis.com/mediapipe-models/hand_landmarker/hand_landmarker/float16/1/hand_landmarker.task",
                  "fbc2a30080c3c557093b5ddfc334698132eb341044ccee322ccf8bcf3607cde1"),
    "depth.onnx": ("https://huggingface.co/onnx-community/depth-anything-v2-small/resolve/"
                   "4472b7362082ad9968fee890ca0f1e5aca36b93d/onnx/model.onnx",
                   "afb6a5c28f3b6bf1618c6e43f02073ef9dfdc70e937502d51603e57b0a1df10c"),
}
for name, (url, digest) in assets.items():
    target = root / name
    if target.is_file() and hashlib.sha256(target.read_bytes()).hexdigest() == digest:
        continue
    print("Downloading " + name, flush=True)
    with urllib.request.urlopen(url, timeout=90) as response:
        data = response.read(110 * 1024 * 1024)
    if hashlib.sha256(data).hexdigest() != digest:
        raise RuntimeError(f"{name} checksum mismatch.")
    temporary = target.with_suffix(".download")
    temporary.write_bytes(data)
    temporary.replace(target)
subprocess.run([str(env / "Scripts" / "python.exe"), "-m", "pip", "install",
                "onnxruntime-directml==1.24.4"], check=True)
(root / "ready-detail-v1").touch()
