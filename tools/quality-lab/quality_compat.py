"""Selection rules shared by the Quality Lab worker and Studio tools."""
import os
from pathlib import Path
import tempfile


def prepare_destination(source, output, *, other_sources=()):
    """Check the real delivery folder before the expensive scratch render."""
    if not output or not str(output).strip():
        raise ValueError("Choose an output video file.")
    target = Path(output).resolve()
    if target.exists() and not target.is_file():
        raise ValueError(f"Choose an output video file, not a folder: {target}")
    if target.exists() and not os.access(target, os.W_OK):
        raise ValueError(f"Choose a writable output file. Cannot replace {target}")
    for item in (source, *other_sources):
        if not item:
            continue
        original = Path(item).resolve()
        if original == target or (target.exists() and original.is_file() and os.path.samefile(original, target)):
            raise ValueError("Choose an output different from the source video.")
    try:
        target.parent.mkdir(parents=True, exist_ok=True)
        # A sibling checks actual write access without truncating an existing edit.
        with tempfile.NamedTemporaryFile(prefix=".cazy-quality-", dir=target.parent):
            pass
    except OSError as error:
        raise ValueError(f"Cannot write to the export folder {target.parent}. "
                         f"Choose another folder or check its permissions. {error}") from error
    return target


def normalize_motion(settings, changed=None):
    """Reconcile native-sample effects in place. Return a user-visible notice."""
    mode = settings.get("motion_blur_mode", "")
    if not isinstance(mode, str) or not mode.startswith("Cazy Fluid Motion"):
        return ""
    if (settings.get("frame_method", "Native / Duplicate") == "Native / Duplicate"
            and settings.get("upscale", "Lanczos") == "Lanczos"):
        return ""

    if changed == "motion_blur_mode":
        settings.update(frame_method="Native / Duplicate", upscale="Lanczos")
        return "Fluid Motion selected Native / Duplicate and Lanczos automatically."

    # An older recipe has no selection order. Keep its frame generation and
    # scaling choices, including any requested AI models, at the original FPS.
    settings["motion_blur_mode"] = "Temporal mix"
    return "Switched to Temporal mix to keep your frame generation and upscaling settings."
