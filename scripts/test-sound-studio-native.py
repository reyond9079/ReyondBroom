#!/usr/bin/env python3
"""Exercise Procedural Sound Studio in a disposable native editor installation."""
import argparse
import itertools
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import uuid

ROOT = Path(__file__).resolve().parents[1]
STORY = {
    "tab_opens_studio", "preserves_dirty_timeline", "factory_selection", "render_control",
    "waveform_from_render", "native_play_control", "macro_real_input", "history_records_edit",
    "generate_control", "eight_variations", "source_saved", "source_reopened", "bake_control",
    "source_save_queued", "source_open_queued",
    "mod_contains_game_wav", "send_control", "timeline_clip_and_source", "timeline_send_is_one_undo",
    "separate_document_state",
    "update_fixture", "update_control", "update_preserves_timeline_edits", "update_undo_restores_immutable_source",
}


def check(runtime, output, width, height, scale=None, theme=None):
    token = "rb22-" + uuid.uuid4().hex[:12]
    windows = os.name == "nt"
    engine = runtime / ("bin/fteqw64.exe" if windows else "fteqw-gl64")
    data = runtime / "ftebroom"
    config = data / (token + ".cfg")
    executable = {"startupinfo": subprocess.STARTUPINFO()} if windows else {}
    if windows:
        executable["startupinfo"].dwFlags |= subprocess.STARTF_USESHOWWINDOW
        executable["startupinfo"].wShowWindow = subprocess.SW_HIDE
    output.mkdir(parents=True)
    mod = output / "mod"
    mod.mkdir()
    mod_name = mod.as_posix()
    if any(c in mod_name for c in '"\r\n;'):
        raise ValueError("The fixture directory name contains an unsupported character.")
    header = f'set ftebroom_test_import_root "{mod_name}"\nset ftebroom_skip_setup 1\n'
    if scale is None:
        script = (ROOT / "tests/sound-studio-ui.cfg").read_text()
        script = script.replace("rb22-studio.png", token + ".png")
        required = STORY
    else:
        script = f"in 4 ftebroom_test_desktop rb22layout {scale} {theme}\nin 6 screenshot {token}.png\nin 7 quit force\n"
        required = {"layout_controls_visible"}
    cmd = [engine, "-ftebroom-child-processes", "-nohome", "-noupdates", "-nosound",
           "-window", "-width", str(width), "-height", str(height), "-condebug", "-basedir", runtime,
           "+exec", "ftebroom.cfg", "+exec", config.name]
    env = dict(os.environ)
    if not windows:
        env.update(SDL_AUDIODRIVER="dummy", LIBGL_ALWAYS_SOFTWARE="1")
        # Xvfb supplies DISPLAY but may inherit stale Wayland variables from
        # WSLg. FTE's Wayland fallback otherwise resets the window to 640x480.
        if env.get("DISPLAY"):
            env.pop("WAYLAND_DISPLAY", None)
            env.pop("WAYLAND_SOCKET", None)
            env["SDL_VIDEODRIVER"] = "x11"
            env["XDG_SESSION_TYPE"] = "x11"
    qconsole = data / "qconsole.log"
    offset = qconsole.stat().st_size if qconsole.is_file() else 0
    config.write_text(header + script, encoding="utf-8")
    try:
        with (output / "stdout.log").open("wb") as log:
            subprocess.run(cmd, cwd=runtime, env=env, stdout=log, stderr=subprocess.STDOUT,
                           check=True, timeout=58, **executable)
        log = (output / "stdout.log").read_text(encoding="utf-8", errors="replace")
        if qconsole.is_file():
            console = qconsole.read_bytes()
            log += console[offset if len(console) >= offset else 0:].decode("utf-8", errors="replace")
        (output / "native.log").write_text(log, encoding="utf-8")
        makes = set(re.findall(r"FTEBROOM_DESKTOP_PASS rb22_(\w+)", log))
        fails = re.findall(r"FTEBROOM_DESKTOP_FAIL rb22_(\w+)|CSQC_Abort|Assertion .*failed", log)
        if fails or required - makes:
            raise RuntimeError(f"Failures {fails}; missing {sorted(required - makes)}. See {output / 'native.log'}")
        screenshot = data / (token + ".png")
        if not screenshot.is_file():
            raise RuntimeError("The editor did not capture the requested screenshot.")
        with screenshot.open("rb") as fp:
            png = fp.read(24)
        dimensions = struct.unpack(">II", png[16:24])
        if dimensions != (width, height):
            raise RuntimeError(f"Expected {width}x{height}, captured {dimensions[0]}x{dimensions[1]}")
        shutil.copy2(screenshot, output / "studio.png")
        screenshot.unlink()
        return {"checks": sorted(makes), "status": "PASS"}
    finally:
        config.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runtime", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--layouts", action="store_true")
    args = parser.parse_args()
    runtime, root = args.runtime.resolve(strict=True), args.output.resolve()
    root.mkdir(parents=True)
    runs = {}
    if args.layouts:
        for (w, h), scale, theme in itertools.product(((1280, 720), (1600, 900), (1920, 1080)),
                                                     (0, 1, 2, 4), ("dark", "light")):
            name = f"{w}x{h}-{100 + scale * 25}-{theme}"
            runs[name] = check(runtime, root / name, w, h, scale, theme)
            print(f"PASS {name}", flush=True)
    else:
        runs["journey"] = check(runtime, root / "journey", 1920, 1080)
        print(f"PASS {len(runs['journey']['checks'])} Studio and Timeline integration checks")
    (root / "native.json").write_text(json.dumps(runs, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
