"""Read-only discovery adapter for the Studio Quality Lab add-on API."""
from pathlib import Path


def find_model_directory(executable, tool):
    root = Path(executable).parent
    if tool == "RealESRGAN":
        models = root / "models"
        if any(p.with_suffix(".bin").is_file() for p in models.glob("*.param")):
            return models
        return None
    for model in sorted(root.glob("rife*")):
        if model.is_dir() and any(p.with_suffix(".bin").is_file() for p in model.glob("*.param")):
            return model
    return None


def addon_status(root, tool):
    name = {"RealESRGAN": "realesrgan-ncnn-vulkan.exe", "RIFE": "rife-ncnn-vulkan.exe"}[tool]
    for relative in (Path("Dependencies/QualityLab") / tool, Path("tools") / tool, Path(tool)):
        executable = Path(root) / relative / name
        if executable.is_file() and find_model_directory(executable, tool):
            return str(executable)
    return None


# Pinned official upstream release assets; no bundled executables are modified.
_RELEASES = {
    "RIFE": ("https://github.com/nihui/rife-ncnn-vulkan/releases/download/20221029/rife-ncnn-vulkan-20221029-windows.zip",
             431540241, "rife-ncnn-vulkan.exe"),
    "RealESRGAN": ("https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip",
                   45474481, "realesrgan-ncnn-vulkan.exe"),
}


def install_addon(root, tool, cancel, status=lambda _text: None, progress=lambda _pct: None):
    import os
    import shutil
    import tempfile
    import urllib.request
    import uuid
    import zipfile

    if os.name != "nt":
        raise ValueError("The pinned AI packages are for Windows.")
    root = Path(root)
    if not root.is_absolute() or tool not in _RELEASES:
        raise ValueError("Choose a valid primary storage root and supported AI addon.")
    url, expected, executable = _RELEASES[tool]
    base = root / "Dependencies" / "QualityLab"
    base.mkdir(parents=True, exist_ok=True)
    destination = base / tool
    with tempfile.TemporaryDirectory(prefix=".cazy-addon-", dir=base) as folder:
        folder = Path(folder)
        archive = folder / "addon.zip"
        status(f"Downloading official {tool} package...")
        with urllib.request.urlopen(url, timeout=30) as response, archive.open("wb") as out:
            total = 0
            while chunk := response.read(1024 * 1024):
                if cancel.is_set():
                    raise RuntimeError("AI addon setup cancelled.")
                total += len(chunk)
                if total > expected:
                    raise RuntimeError("Addon archive is larger than the pinned release asset.")
                out.write(chunk)
                progress(min(85, int(85 * total / expected)))
        if total != expected:
            raise RuntimeError("Addon download does not match the official release size.")
        extracted = folder / "extract"
        extracted.mkdir()
        status(f"Extracting and checking {tool} model files...")
        with zipfile.ZipFile(archive) as zipped:
            members = zipped.infolist()
            if sum(m.file_size for m in members) > 2 * 1024 ** 3:
                raise RuntimeError("Addon archive exceeds the extraction size limit.")
            for member in members:
                if cancel.is_set():
                    raise RuntimeError("AI addon setup cancelled.")
                relative = Path(member.filename.replace("\\", "/"))
                if relative.is_absolute() or relative.drive or ".." in relative.parts or (member.external_attr >> 16) & 0o170000 == 0o120000:
                    raise RuntimeError("Unexpected path in addon archive.")
                zipped.extract(member, extracted)
        choices = [p for p in extracted.rglob(executable) if find_model_directory(p, tool)]
        if len(choices) != 1:
            raise RuntimeError("The downloaded package did not contain one valid executable/model folder.")
        if cancel.is_set():
            raise RuntimeError("AI addon setup cancelled.")
        staged = choices[0].parent
        backup = base / (".cazy-addon-backup-" + uuid.uuid4().hex)
        had_old = destination.exists()
        if had_old:
            destination.rename(backup)
        try:
            staged.rename(destination)
            if not addon_status(root, tool):
                raise RuntimeError("The installed addon could not be verified.")
        except Exception:
            if destination.exists():
                shutil.rmtree(destination)
            if had_old:
                backup.rename(destination)
            raise
        if had_old:
            shutil.rmtree(backup, ignore_errors=True)
        progress(100)
        status(f"{tool} installed and model files verified.")
