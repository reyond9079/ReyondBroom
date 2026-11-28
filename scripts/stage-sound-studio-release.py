#!/usr/bin/env python3
"""Transfer the byte-identical RB-22 packages without rebuilding them."""
import argparse
import os
from pathlib import Path
import re
import runpy
import shutil
import stat
import sys
import tempfile
import zipfile


MAX_BYTES = 4 * 1024**3
PACKAGE_CHECK = runpy.run_path(str(Path(__file__).with_name("check-texture-studio-release.py")))


def asset_paths(version):
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+-alpha\.[0-9]+", version):
        raise ValueError("Expected an alpha release version")
    paths = {}
    for platform in PACKAGE_CHECK["PLATFORMS"]:
        extension = "zip" if platform.startswith("Windows-") else "tar.gz"
        prefix = f"release-packages-{platform}/ReyondBroom-{version}-{platform}"
        for suffix in ("." + extension, "-Sources.zip"):
            paths[prefix + suffix] = MAX_BYTES
            paths[prefix + suffix + ".sha256"] = 1024
    return paths


def verify(root, version, expected_digest):
    directories = {f"release-packages-{platform}" for platform in PACKAGE_CHECK["PLATFORMS"]}
    if {entry.name for entry in root.iterdir()} != directories:
        raise ValueError("Unexpected package directories")
    actual = PACKAGE_CHECK["candidate_digest"](root, version)
    if actual != expected_digest:
        raise ValueError("Package set does not match the approved SHA-256")


def pack(root, destination, version, digest, paths):
    # Local QA directories may contain extracted install trees alongside the
    # archives. Copy only the release payload, then verify that exact copy.
    sources = [root / name for name in paths]
    for source in sources:
        if source.resolve() != source or not source.is_file():
            raise ValueError(f"Missing or linked release asset: {source.name}")
    require_size(sum(source.stat().st_size for source in sources))
    with tempfile.TemporaryDirectory(dir=destination.parent) as work:
        work = Path(work)
        selected = work / "files"
        for name, source in zip(paths, sources):
            target = selected / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, target)
        require_size(sum((selected / name).stat().st_size for name in paths))
        verify(selected, version, digest)
        bundle = work / "bundle.zip"
        with zipfile.ZipFile(bundle, "w", compression=zipfile.ZIP_STORED) as archive:
            for name in paths:
                archive.write(selected / name, name)
        require_size(bundle.stat().st_size)
        os.link(bundle, destination)


def require_size(size):
    if not 0 < size <= MAX_BYTES:
        raise ValueError("Package transport exceeds its configured size")


def unpack(bundle, destination, version, digest, paths):
    require_size(bundle.stat().st_size)
    if destination.exists():
        raise FileExistsError(destination)
    with tempfile.TemporaryDirectory(dir=destination.parent) as work:
        selected = Path(work) / "files"
        with zipfile.ZipFile(bundle) as archive:
            entries = archive.infolist()
            if len(entries) != len(paths) or {e.filename for e in entries} != paths.keys():
                raise ValueError("Unexpected or duplicate package archive entries")
            require_size(sum(entry.file_size for entry in entries))
            for entry in entries:
                kind = stat.S_IFMT(entry.external_attr >> 16)
                if (entry.compress_type != zipfile.ZIP_STORED or entry.compress_size != entry.file_size
                        or not 0 < entry.file_size <= paths[entry.filename]
                        or kind not in (0, stat.S_IFREG) or entry.flag_bits & 1):
                    raise ValueError(f"Invalid package archive entry: {entry.filename}")
                target = selected / entry.filename
                target.parent.mkdir(parents=True, exist_ok=True)
                with archive.open(entry) as source, target.open("xb") as output:
                    shutil.copyfileobj(source, output)
        verify(selected, version, digest)
        selected.rename(destination)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("pack", "unpack", "verify"))
    parser.add_argument("source", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--version", required=True)
    parser.add_argument("--digest", required=True)
    args = parser.parse_args()
    try:
        paths = asset_paths(args.version)
        if not re.fullmatch(r"[0-9a-f]{64}", args.digest):
            raise ValueError("Expected a lowercase SHA-256")
        source = args.source.resolve(strict=True)
        if args.mode == "verify":
            verify(source, args.version, args.digest)
        else:
            if args.output is None:
                raise ValueError(f"{args.mode} requires --output")
            destination = args.output.absolute()
            action = pack if args.mode == "pack" else unpack
            action(source, destination, args.version, args.digest, paths)
    except (OSError, ValueError, RuntimeError, zipfile.BadZipFile) as error:
        print(f"RB-22 package transport blocked: {error}", file=sys.stderr)
        return 1
    print(f"PASS RB-22 package {args.mode}: {args.digest}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
