#!/usr/bin/env python3
"""Build the headless RB-22 checks and exercise the CLI with an independent WAV decoder."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import wave

ROOT = Path(__file__).resolve().parents[1]


def run(*args, capture_output=False, **kwargs):
    return subprocess.run([str(a) for a in args], check=True, capture_output=capture_output, **kwargs)


def build(compiler, source, target, sanitize):
    flags = ['-std=c++17', '-ffp-contract=off', '-pthread', '-O2']
    if sanitize:
        flags += ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']
    libs = ['-ldl'] if os.name != 'nt' else ['-static', '-lshell32']
    run(compiler, *flags, ROOT / source, *libs, '-o', target)


def check_wav(file, metadata):
    assert hashlib.sha256(file.read_bytes()).hexdigest() == metadata['sha256']
    with wave.open(str(file), 'rb') as reader:
        assert reader.getframerate() == metadata['rate']
        assert reader.getnchannels() == metadata['channels']
        assert reader.getsampwidth() * 8 == metadata['bits']
        assert reader.getnframes() == metadata['frames']
        assert len(reader.readframes(metadata['frames'])) == metadata['frames'] * metadata['channels'] * metadata['bits'] // 8


def verify_cli(cli, root):
    factory = root / 'factory'
    factory.mkdir()
    catalog = json.loads(run(cli, 'presets', '--output', factory, capture_output=True).stdout)
    assert catalog['caseCount'] == len(list(factory.glob('*.rbsound'))) == 200
    cases = root / 'cases'
    cases.mkdir()
    for name in ('plate-boot', 'ridge-wind'):
        source = factory / (name + '.rbsound')
        run(cli, 'validate', source, '--report', root / (name + '.json'))
        (cases / source.name).write_bytes(source.read_bytes())
    seeds = root / 'seeds.json'
    seeds.write_text('["0","18446744073709551615"]', encoding='utf-8')
    baked = root / 'baked'
    report = root / 'batch.json'
    run(cli, 'batch', cases, '--seeds', seeds, '--profiles', 'all', '--output', baked, '--report', report)
    batch = json.loads(report.read_text(encoding='utf-8'))
    assert batch['caseCount'] == 28
    assert len(batch['cases']) == len(list(baked.glob('*.wav'))) == 28
    for entry in batch['cases']:
        file = baked / entry['filename']
        check_wav(file, entry)
        run(cli, 'verify', file, '--manifest', file.with_suffix('.manifest.json'),
            '--report', root / 'verified.json')
    # Input protection must prevent a successful render from replacing its source.
    source = cases / 'plate-boot.rbsound'
    original = source.read_bytes()
    unicode_source = root / 'звук-Ω.rbsound'
    unicode_source.write_bytes(original)
    run(cli, 'validate', unicode_source, '--report', root / 'unicode.json')
    failure = subprocess.run(
        [cli, 'render', source, '--profile', 'q1.conservative', '--output', root / 'x.wav', '--report', source],
        capture_output=True,
    )
    assert failure.returncode == 5 and not (root / 'x.wav').exists() and source.read_bytes() == original
    print('PASS 28 profile exports verified through Python wave, plus guarded CLI writes')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--cxx', default=os.environ.get('CXX', 'g++'))
    parser.add_argument('--seeds', type=int, choices=range(1, 33), default=1)
    parser.add_argument('--sanitize', action='store_true')
    parser.add_argument('--full-acoustics', action='store_true')
    args = parser.parse_args()
    root = args.output.resolve()
    root.mkdir(parents=True, exist_ok=False)
    suffix = '.exe' if os.name == 'nt' else ''
    core = root / ('sound-studio-core' + suffix)
    cli = root / ('rb-sound' + suffix)
    build(args.cxx, 'tests/sound-studio-core.cpp', core, args.sanitize)
    flags = ['--full-acoustics'] if args.full_acoustics else []
    run(core, root / 'core', args.seeds, *flags)
    build(args.cxx, 'tools/rb-sound.cpp', cli, args.sanitize)
    verify_cli(cli, root)


if __name__ == '__main__':
    main()
