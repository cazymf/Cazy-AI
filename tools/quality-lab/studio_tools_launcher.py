"""Native CAI launches the original Studio utilities in an isolated Tk process."""
import argparse
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import traceback


def analysis_interpreter(primary):
    """Try existing CAI runtimes only when the launcher's Python lacks analysis packages."""
    modules = ("tkinter", "PIL", "numpy", "cv2")
    if all(importlib.util.find_spec(name) for name in modules):
        return None
    root = Path(primary)
    if not root.is_absolute() or str(root).startswith(("\\\\", "//")):
        return None
    for relative in ("QualityLab/RealBasicVSRPython", "VectorMotion"):
        env = root / "Dependencies" / relative
        python = env / "Scripts" / "python.exe"
        if not (env / "pyvenv.cfg").is_file() or not python.is_file() or python == Path(sys.executable):
            continue
        try:
            if not python.resolve().is_relative_to(root.resolve()):
                continue
            # Import in isolation. A package directory alone does not prove
            # the Python bindings and their native DLLs can actually load.
            result = subprocess.run([str(python), "-I", "-B", "-c",
                                     "import cv2,numpy,tkinter;from PIL import ImageTk,ImageFont"],
                                    capture_output=True, timeout=15,
                                    creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            if result.returncode == 0:
                return python
        except (OSError, subprocess.SubprocessError):
            continue
    # Retain the usable parts of the original UI on portable installations.
    return None


def configure_local_media(args, prior):
    """Use the same verified grade filters as the native Quality Lab."""
    import engine
    import install_ai_addons
    import quality_engine

    primary = Path(args.primary) if args.primary else prior.parent / "CazyAI"
    folders = (primary / "Dependencies" / "QualityLab", prior / "ffmpeg-compat",
               Path(args.state).parent / "QualityLab" / "CazyStudio" / "ffmpeg-compat")
    candidates = (directory / "ffmpeg-win-x86_64-v7.1.exe" for directory in folders)
    verified = next((tool for tool in candidates if install_ai_addons.verified_media_tool(tool)), None)
    engine.get_ffmpeg = lambda: str(verified) if verified else args.ffmpeg
    engine.get_ffprobe = lambda: args.ffprobe
    # The OCR fallback checks this candidate with is_file(). Never let it
    # launch a stale unverified executable from another application's cache.
    quality_engine._legacy_ffmpeg_cache_path = lambda: verified or Path()

    def local_only(status=None, cancel=None):
        if verified:
            return str(verified)
        raise RuntimeError("Open Quality Lab → Advanced → Media tools in CAI to install compatible FFmpeg.")

    quality_engine._ensure_legacy_ffmpeg = local_only


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mode", choices=("director", "creative", "highlights", "music"), required=True)
    parser.add_argument("--ffmpeg", required=True)
    parser.add_argument("--ffprobe", required=True)
    parser.add_argument("--primary", required=True)
    parser.add_argument("--state", required=True)
    parser.add_argument("--source", default="")
    args = parser.parse_args()
    runtime = analysis_interpreter(args.primary) if args.mode != "music" else None
    if runtime:
        return subprocess.call([str(runtime), "-B", "-E", "-s", str(Path(__file__).resolve()), *sys.argv[1:]],
                               creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    import tkinter as tk
    from tkinter import messagebox, ttk
    root = tk.Tk()
    root.withdraw()
    try:
        # Keep Studio's original preferences and queue untouched. Import only
        # when a CAI companion preference file doesn't already exist.
        prior = Path(os.environ.get("LOCALAPPDATA", "")) / "CazyStudio"
        isolated = Path(args.state)
        target = isolated / "CazyStudio"
        target.mkdir(parents=True, exist_ok=True)
        for name in ("render_presets.json", "autodirector_queue.json"):
            if not (target / name).exists() and (prior / name).is_file():
                shutil.copy2(prior / name, target / name)
        os.environ["LOCALAPPDATA"] = str(isolated)
        tempfile.tempdir = str(isolated)
        configure_local_media(args, prior)
        import quality_engine
        import quality_ui
        import studio_tools as tools
        original_addons = quality_engine.local_addons
        quality_engine.local_addons = lambda ignored: original_addons(args.primary)
        root.title("Cazy AI — Studio Tools")
        root.geometry("1420x860")
        root.minsize(1000, 650)
        root.configure(bg=tools.BG)
        style = ttk.Style(root)
        try:
            style.theme_use("clam")
        except tk.TclError:
            pass
        style.configure("Field.TCombobox", padding=4)
        root.open_quality_lab = lambda selected_preset=None, source_path=None: quality_ui.QualityLab(
            root, suggested_path=source_path, selected_preset=selected_preset)
        director = tools.AutoDirectorView(root)
        director.pack(fill="both", expand=True)
        if args.source and Path(args.source).is_file():
            tools._autodirector_add(director.state, [args.source])
            director.refresh()
            wanted = os.path.normcase(str(Path(args.source).resolve()))
            for i, item in enumerate(director.state["queue"]):
                if os.path.normcase(item["path"]) == wanted:
                    director.tree.selection_set(str(i))
                    director.tree.see(str(i))
                    break
            director.save()
        root.deiconify()
        if args.mode == "creative":
            director.open_creative_lab()
        elif args.mode == "highlights":
            director.open_highlight_finder()
        elif args.mode == "music":
            director.open_music_hunter()
        root.mainloop()
    except Exception as error:
        traceback.print_exc()
        messagebox.showerror("Cazy AI Studio Tools", str(error) + "\n\nRequires a local Python runtime with Tk, Pillow, and tool-specific dependencies.", parent=root)
        root.destroy()
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
