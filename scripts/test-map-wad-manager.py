#!/usr/bin/env python3
"""Exercise the worldspawn WAD list through real editor input."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

from editor_os_input import NativeInput, read_ui_json


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runtime", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    repo = Path(__file__).resolve().parents[1]
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    root = out / "editor"
    shutil.copytree(args.runtime, root)
    data = root / "ftebroom"
    game = out / "game"
    subprocess.run([sys.executable, str(repo / "tests/make-quake1-fixture.py"), str(game)], cwd=repo, check=True)
    mod = game / "id1"
    maps = out / "maps and wads"
    maps.mkdir()
    wad = (mod / "test textures.wad").read_bytes()
    names = ["a first.wad", "b second.wad", "c third.wad"]
    for i, name in enumerate(names):
        variant = bytearray(wad)
        variant[52] = i * 45 + 8
        (maps / name).write_bytes(variant)
    source = (game / "editor/ftebroom/maps/build-fixture.map").read_text()
    source = source.replace('"classname" "worldspawn"', '"classname" "worldspawn"\n"wad" ' + json.dumps(";".join(names[:2])), 1)
    map_file = maps / "material test.map"
    map_file.write_text("// ReyondBroom profile=quake1 format=quake-standard\n" + source)
    for folder in (root, data):
        (folder / "ftebroom-project.txt").write_text(mod.as_posix())
        (folder / "ftebroom-game-profile.txt").write_text('2 0 "" "" "" ""\n')
        (folder / "ftebroom-quake1.txt").write_text(' '.join(json.dumps(item) for item in ("", mod.as_posix(), "", "")) + ' 0 0 ""\n')
    (data / "wad-manager.cfg").write_text(
        "exec ftebroom.cfg\nset ftebroom_browser132_qa 1\n"
        "in 10 ftebroom_test_filepath open " + json.dumps(map_file.as_posix()) + "\n")
    state = data / "browser132-live.json"
    state.unlink(missing_ok=True)
    engine = root / ("bin/fteqw64.exe" if os.name == "nt" else "fteqw-gl64")
    renderer = os.environ.get("RB_QA_RENDERER")
    render = ["+set", "vid_renderer", renderer] if renderer else []
    with (out / "editor.log").open("wb") as stream:
        process = subprocess.Popen([str(engine), *render, "-ftebroom-child-processes", "-nohome",
            "-noupdates", "-nosound", "-window", "-width", "1440", "-height", "960", "-basedir", str(root),
            "+set", "ftebroom_skip_setup", "1", "+set", "ftebroom_input_qa", "1",
            "+exec", "wad-manager.cfg"], cwd=root, stdout=stream, stderr=subprocess.STDOUT,
            env={**os.environ, "LIBGL_ALWAYS_SOFTWARE": "1"})

        def live():
            return read_ui_json(state)

        def wait(predicate, timeout=45):
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                if process.poll() is not None:
                    raise RuntimeError("Editor exited before completing the WAD test")
                try:
                    result = predicate()
                    if result:
                        return result
                except (FileNotFoundError, json.JSONDecodeError, KeyError, PermissionError):
                    pass
                time.sleep(.07)
            raise AssertionError("Expected WAD manager state did not appear")

        ui = NativeInput(process, state, live, wait, out, focus_required=True)
        checks = []

        def click(key):
            ui.settle()
            rect = wait(lambda: (item if (item := live()["widgets"].get(key)) and item["visible"] else None))
            ui.click(rect["x"] + rect["width"] / 2, rect["y"] + rect["height"] / 2)

        def expect_order(expected, label):
            wait(lambda: not live().get("assetsLoading", True) and
                 [Path(path).name for path in live()["mapWads"]] == expected)
            checks.append(label)
            print("PASS", label, flush=True)

        def alias():
            shader = (data / "scripts/ftebroom-quake1.shader").read_text()
            match = re.search(r"^textures/q1test\s*\{\s*\{\s*map (\S+)", shader, re.M)
            return match.group(1) if match else None

        try:
            wait(lambda: "tab/Entity" in live()["widgets"])
            ui.position()
            expect_order(names[:2], "worldspawn references mount in their saved order")
            click("tab/Entity")
            wait(lambda: "entity/properties" in live()["widgets"])
            if "wad/property" not in live()["widgets"]:
                click("entity/properties")
            click("wad/property")
            wait(lambda: live()["widgets"].get("wad/reload", {}).get("visible"))
            original_alias = wait(alias)
            click("wad/entry/1")
            click("wad/up")
            expect_order([names[1], names[0]], "Move up changes resource priority")
            wait(lambda: alias() and alias() != original_alias)
            click("wad/down")
            expect_order(names[:2], "Move down restores resource priority")
            wait(lambda: alias() == original_alias)
            click("wad/add")
            click("wad/pick/" + names[2])
            expect_order(names, "Add WAD appends its map-relative reference")
            added_alias = wait(alias)
            path = maps / names[2]
            contents = bytearray(path.read_bytes())
            contents[52] ^= 63
            path.write_bytes(contents)
            click("wad/reload")
            wait(lambda: alias() and alias() != added_alias)
            checks.append("Reload WADs reindexes the edited resource on disk")
            click("wad/remove")
            expect_order(names[:2], "Remove detaches the reference")
            assert path.is_file()
            click("wad/close")
            ui.key("z", ("ctrl",))
            expect_order(names, "Undo restores the detached WAD")
            click("wad/property")
            click("wad/entry/2")
            click("wad/up")
            final = [names[0], names[2], names[1]]
            expect_order(final, "final order before save")
            click("wad/close")
            ui.console('ftebroom_test_filepath save ' + json.dumps(map_file.as_posix()))
            wait(lambda: ('"wad" "' + ";".join(final) + '"') in map_file.read_text())
            ui.console('ftebroom_test_filepath open ' + json.dumps(map_file.as_posix()))
            expect_order(final, "save and reopen preserve the ordered worldspawn property")
            (out / "results.json").write_text(json.dumps(checks, indent=2) + "\n")
        finally:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=15)


if __name__ == "__main__":
    main()
