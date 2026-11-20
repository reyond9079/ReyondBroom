#!/usr/bin/env python3
"""Verify RB-22 evidence against the frozen candidate and, for release, owner signatures."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys


def numbered(prefix, count):
    return {f"{prefix}-{i:02}" for i in range(1, count + 1)}


PLATFORMS = {"windows", "linux", "linux-sdl2"}
GAMES = {"q1", "q2-classic", "q3", "goldsrc", "fte"}
REQUIRED = {
    "G0": {"source-and-dependencies", "toolchain", "baseline-audio", "baseline-package-hashes"},
    "G1": numbered("DSP", 12) | numbered("DOC", 6) | numbered("VAR", 7)
          | {"asan", "ubsan", "cross-platform-determinism"},
    "G2": {"catalogue-200", "seed-matrix-32x200", "acoustics-44100-48000", "all-target-conversions",
           "loop-seams", "profile-resampling", "presets-license"},
    "G3": numbered("UI", 10) | {"scripted-user-journey"}
          | {f"{w}x{h}-{scale}-{theme}"
             for w, h in [(1280, 720), (1600, 900), (1920, 1080)]
             for scale in (100, 125, 150, 200) for theme in ("dark", "light")},
    "G4": numbered("INT", 6) | numbered("EXP", 7)
          | {f"{game}-{case}" for game in GAMES for case in numbered("RUN", 9)}
          | {"timeline-core", "timeline-ui", "audio-archives", "map-binding-undo", "event-fixtures"},
    "G5": {"fuzz-json-60m", "fuzz-wav-60m", "fuzz-manifest-60m", "fuzz-graph-60m",
           "tsan", "cancel-1000", "open-close-100", "short-render-10000", "playback-60m",
           "memory-budget", "time-budget", "handle-and-thread-cleanup"},
    "G6": {f"{platform}-{case}" for platform in PLATFORMS for case in
           ("startup", "version", "manifest", "sources", "sha256", "licenses")},
}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def load(path):
    def unique(pairs):
        obj = dict(pairs)
        require(len(obj) == len(pairs), "duplicate JSON key")
        return obj
    with path.open(encoding="utf-8") as f:
        return json.load(f, object_pairs_hook=unique)


def check_hex(value, length):
    return isinstance(value, str) and re.fullmatch(f"[0-9a-f]{{{length}}}", value)


def sha256(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def safe_file(root, name):
    relative = Path(name)
    require(not relative.is_absolute() and ".." not in relative.parts and ":" not in name and "\\" not in name,
            "unsafe evidence path")
    leaf = (root / relative).resolve(strict=True)
    require(leaf.is_relative_to(root) and leaf.is_file(), "evidence escaped its directory")
    return leaf


def check_evidence(root, gate, candidate, cases):
    report = load(safe_file(root, f"{gate}.json"))
    require(report.get("schemaVersion") == 1 and report.get("gate") == gate and report.get("candidate") == candidate,
            f"{gate} candidate or schema mismatch")
    require(report.get("status") == "PASS", f"{gate} is not green")
    results = report.get("cases", {})
    require(isinstance(results, dict) and cases <= results.keys(), f"{gate} is missing mandatory cases")
    require(all(row.get("status") == "PASS" for row in results.values()), f"{gate} contains failed or skipped cases")
    evidence = report.get("evidence", {})
    require(isinstance(evidence, dict) and evidence, f"{gate} has no evidence")
    for name, expected in evidence.items():
        require(check_hex(expected, 64) and sha256(safe_file(root, name)) == expected, f"{gate} evidence hash mismatch")
    for row in results.values():
        require(row.get("count", 0) > 0 and row.get("evidence") in evidence, f"{gate} contains an empty case")


def check_owner(root, gate, candidate, key):
    statement = safe_file(root, f"{gate}.json")
    signature = safe_file(root, f"{gate}.sig")
    subprocess.run(["openssl", "dgst", "-sha256", "-verify", str(key), "-signature", str(signature), str(statement)],
                   check=True, capture_output=True)
    report = load(statement)
    require(report == {"schemaVersion": 1, "gate": gate, "candidate": candidate, "decision": "approved"},
            f"{gate} approval does not match the frozen candidate")


def check(root, revision, profile, dependencies, toolchain, packages, owner_key=None):
    require(check_hex(revision, 40), "invalid Git revision")
    require(all(check_hex(v, 64) for v in (profile, dependencies, toolchain, packages)), "invalid candidate hash")
    candidate = {"revision": revision, "profiles": profile, "dependencies": dependencies,
                 "toolchain": toolchain, "packages": packages}
    for gate, cases in REQUIRED.items():
        check_evidence(root, gate, candidate, cases)
    if owner_key is not None:
        check_owner(root, "G7", candidate, owner_key)
        check_owner(root, "G8", candidate, owner_key)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("evidence", type=Path)
    p.add_argument("--revision", required=True)
    p.add_argument("--profiles", required=True)
    p.add_argument("--dependencies", required=True)
    p.add_argument("--toolchain", required=True)
    p.add_argument("--packages", required=True)
    p.add_argument("--release", action="store_true")
    p.add_argument("--owner-key", type=Path)
    args = p.parse_args()
    try:
        require(not args.release or args.owner_key is not None, "release requires the trusted owner key")
        check(args.evidence.resolve(strict=True), args.revision, args.profiles, args.dependencies,
              args.toolchain, args.packages, args.owner_key if args.release else None)
    except (OSError, ValueError, AttributeError, TypeError, subprocess.CalledProcessError) as error:
        print(f"RB-22 gate blocked: {error}", file=sys.stderr)
        return 7
    print("PASS RB-22 release gates" if args.release else "PASS RB-22 technical evidence")
    return 0


if __name__ == "__main__":
    sys.exit(main())
