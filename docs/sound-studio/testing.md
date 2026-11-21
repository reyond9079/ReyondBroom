# RB-22 checks

Run the headless suite with C++17 GCC or MinGW-w64 and Python.

```sh
python3 scripts/test-sound-studio.py --output /tmp/rb22-core --seeds 32
python3 scripts/test-sound-studio.py --output /tmp/rb22-sanitized --sanitize
python3 scripts/test-sound-studio.py --output /tmp/rb22-acoustics --seeds 32 --full-acoustics
```

The output directory must be new. The checks cover document validation,
PCG32, signal measurements, loop metadata, deterministic quantization,
storage, locks and library bounds. The CLI test reads profile outputs
with Python's independent WAV reader.

Run the desktop journey and layout matrix in disposable installations
with `scripts/test-sound-studio-native.py <runtime> --output <new-directory>`
and `--layouts`. Run the tool under Xvfb on a Linux host without a display.
The runner keeps screenshots and logs and checks the actual screenshot
dimensions. Record real game audio capture and executable identity
separately for playback evidence.

`scripts/check-sound-studio-gates.py` checks the source revision,
profile inputs, packages and required evidence files. Release mode also
requires separate signatures for listening acceptance and publication.
The trusted owner public key is read from the protected release
environment. The development branch does not configure that environment.
