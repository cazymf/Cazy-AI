"""Discovery and explicitly requested setup of optional Quality Lab tools."""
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


# The GPL build is optional. CAI never bundles the executable. Only the
# explicitly confirmed setup job retrieves the pinned upstream wheel.
_MEDIA_NAME = "ffmpeg-win-x86_64-v7.1.exe"
_MEDIA_SIZE = 87_638_016
_MEDIA_SHA256 = "2ce797a0f88d7f067180338fb227f7b1928ea727bd9a4d7a1d022f7c52af71a3"
_WHEEL_SIZE = 31_246_824
_GPL_SHA256 = "8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903"


def verified_media_tool(executable):
    """Check the complete binary off the UI thread before allowing execution."""
    import hashlib

    if not executable:
        return False
    path = Path(executable)
    try:
        if not path.is_absolute() or not path.is_file() or path.stat().st_size != _MEDIA_SIZE:
            return False
        digest = hashlib.sha256()
        with path.open("rb") as source:
            while chunk := source.read(1024 * 1024):
                digest.update(chunk)
        return digest.hexdigest() == _MEDIA_SHA256
    except OSError:
        return False


def install_media_tools(root, license_file, cancel, status, progress):
    import hashlib
    import shutil
    import sys
    import tempfile
    import urllib.request
    import uuid
    import zipfile
    from urllib.parse import urlsplit
    from quality_engine import _LEGACY_FFMPEG_WHEEL_URL as url, _LEGACY_FFMPEG_WHEEL_SHA256 as wheel_hash

    class NoRedirect(urllib.request.HTTPRedirectHandler):
        def redirect_request(self, *args, **kwargs):
            raise RuntimeError("The media tool download redirected. No files were installed.")

    def check_cancel():
        if cancel.is_set():
            raise RuntimeError("Media tool setup cancelled.")

    check_cancel()
    root = Path(root)
    if sys.platform != "win32" or not root.is_absolute() or root.drive.startswith("\\\\"):
        raise ValueError("Choose a local Windows data drive in Storage and Resources.")
    origin = urlsplit(url)
    if origin.scheme != "https" or origin.netloc != "files.pythonhosted.org" or origin.query or origin.fragment:
        raise ValueError("Unsupported Quality Lab media download location.")
    base = root / "Dependencies" / "QualityLab"
    if not base.resolve().is_relative_to(root.resolve()):
        raise ValueError("The Quality Lab tool folder leads outside the selected storage root.")
    destination = base / _MEDIA_NAME
    if destination.is_symlink() or (destination.exists() and not destination.is_file()):
        raise ValueError("The media tool path is not a regular file. Choose another storage folder.")
    if verified_media_tool(destination):
        return f"FFmpeg 7.1 is already verified at {destination}"
    license_path = Path(license_file)
    if not license_path.is_absolute() or not license_path.is_file() or license_path.stat().st_size > 65536:
        raise ValueError("Missing GPL license. Repair the CAI installation before installing media tools.")
    gpl = license_path.read_bytes()
    if hashlib.sha256(gpl).hexdigest() != _GPL_SHA256:
        raise ValueError("GPL license verification failed. Repair the CAI installation and retry.")
    base.mkdir(parents=True, exist_ok=True)
    if shutil.disk_usage(base).free < _WHEEL_SIZE + _MEDIA_SIZE + 8 * 1024 ** 2:
        raise OSError("Free at least 130 MB on the selected data drive for media tool setup.")
    with tempfile.TemporaryDirectory(prefix=".cazy-media-", dir=base) as directory:
        folder = Path(directory)
        archive = folder / "upstream.whl"
        status("Downloading the pinned imageio-ffmpeg 0.6.0 Windows package from PyPI…")
        digest = hashlib.sha256()
        total = 0
        check_cancel()
        with urllib.request.build_opener(NoRedirect).open(url, timeout=30) as response, archive.open("xb") as out:
            if response.geturl() != url or response.status != 200:
                raise RuntimeError("Unexpected response from the media tool download.")
            while chunk := response.read(1024 * 1024):
                check_cancel()
                total += len(chunk)
                if total > _WHEEL_SIZE:
                    raise RuntimeError("The media package exceeds its expected size.")
                digest.update(chunk)
                out.write(chunk)
                progress(int(80 * total / _WHEEL_SIZE))
        if total != _WHEEL_SIZE or digest.hexdigest() != wheel_hash:
            raise RuntimeError("Media package checksum mismatch. No tools were changed.")
        check_cancel()
        status("Verifying the FFmpeg executable and license…")
        staged = folder / _MEDIA_NAME
        with zipfile.ZipFile(archive) as wheel:
            matches = [item for item in wheel.infolist() if item.filename == "imageio_ffmpeg/binaries/" + _MEDIA_NAME]
            if len(matches) != 1 or matches[0].file_size != _MEDIA_SIZE:
                raise RuntimeError("The release wheel has an unexpected FFmpeg payload.")
            with wheel.open(matches[0]) as src, staged.open("xb") as dst:
                while chunk := src.read(1024 * 1024):
                    check_cancel()
                    dst.write(chunk)
                    progress(80 + int(18 * dst.tell() / _MEDIA_SIZE))
            wrapper_license = wheel.read("imageio_ffmpeg-0.6.0.dist-info/LICENSE")
        if not verified_media_tool(staged):
            raise RuntimeError("FFmpeg executable checksum mismatch. No tools were changed.")
        notice = destination.with_suffix(".NOTICE.txt")
        contents = (
            f"FFmpeg 7.1 Windows x64 essentials build, Copyright (c) the FFmpeg developers.\n"
            f"GNU General Public License version 3 or later, without warranty. See below.\n"
            f"Build provider: https://www.gyan.dev/ffmpeg/builds/\n"
            f"FFmpeg source: https://ffmpeg.org/releases/ffmpeg-7.1.tar.xz\n"
            f"License information: https://ffmpeg.org/legal.html\n"
            f"Downloaded separately from https://pypi.org/project/imageio-ffmpeg/0.6.0/\n"
            f"Wheel: {url}\nSHA-256: {wheel_hash}\n"
            f"Executable: {_MEDIA_NAME}\nSHA-256: {_MEDIA_SHA256}\n\n"
            f"imageio-ffmpeg wrapper notice (separate from FFmpeg):\n"
        ).encode("utf-8") + wrapper_license + b"\n\nFFmpeg license:\n" + gpl
        if notice.is_symlink() or (notice.exists() and (not notice.is_file() or notice.stat().st_size != len(contents)
                                                        or notice.read_bytes() != contents)):
            raise RuntimeError(f"Cannot replace a different notice at {notice}. No tools were changed.")
        staged_notice = folder / notice.name
        staged_notice.write_bytes(contents)
        check_cancel()
        # Stage beside the destination. Never remove an unknown previous
        # executable, and restore its original name if publication fails.
        previous = None
        created_notice = False
        try:
            if not notice.exists():
                staged_notice.rename(notice)
                created_notice = True
            if destination.exists():
                previous = destination.with_suffix(".backup-" + uuid.uuid4().hex)
                destination.rename(previous)
            staged.rename(destination)
        except OSError:
            if previous and previous.exists():
                previous.rename(destination)
            if created_notice:
                notice.unlink(missing_ok=True)
            raise
        progress(100)
        message = f"FFmpeg 7.1 verified at {destination}"
        return message + (f"\nPrevious copy preserved at {previous}" if previous else "")
