# RB-22 checks

Run the headless suite with C++17 GCC or MinGW-w64 and Python.

```sh
python3 scripts/test-sound-studio.py --output /tmp/rb22-core --seeds 32
python3 scripts/test-sound-studio.py --output /tmp/rb22-sanitized --sanitize
```

The output directory must be new. The checks cover document validation,
PCG32, signal measurements, loop metadata, deterministic quantization,
storage, locks and library bounds. The CLI test reads profile outputs
with Python's independent WAV reader.

Run the desktop scenarios in disposable installations with
`tests/sound-studio-ui.cfg`. Point `ftebroom_test_import_root` to an
existing empty fixture directory. Preserve logs and screenshots at each
resolution. A dummy output driver measures the editor's digital
submission only. Record actual runtime, audio capture and entitlement
separately for game playback evidence.
