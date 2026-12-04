"""Native CAI launches the original Studio utilities in an isolated Tk process."""
import argparse
import os
from pathlib import Path
import shutil
import sys
import traceback
import tkinter as tk
from tkinter import messagebox, ttk


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mode", choices=("director", "creative", "highlights", "music"), required=True)
    parser.add_argument("--ffmpeg", required=True)
    parser.add_argument("--ffprobe", required=True)
    parser.add_argument("--primary", required=True)
    parser.add_argument("--state", required=True)
    parser.add_argument("--source", default="")
    args = parser.parse_args()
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
        import engine
        import quality_engine
        import quality_ui
        import studio_tools as tools
        engine.get_ffmpeg = lambda: args.ffmpeg
        engine.get_ffprobe = lambda: args.ffprobe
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
