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
