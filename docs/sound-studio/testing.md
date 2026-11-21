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
The owner configures the trusted `RB22_OWNER_PUBLIC_KEY` repository
variable. To import the signed evidence, run **Procedural Sound Studio
checks** on the candidate commit on `main`. Supply
`rb22_evidence_commit` for its direct child containing
`qa/rb-22/evidence` and `rb22_package_sha256` for the frozen package set.
The read-only job checks the evidence and both signatures before it
uploads `rb22-release-evidence`. The release workflow takes the successful
run ID as `rb22_evidence_run_id` and verifies the signatures again against
the package checksum it is about to publish.
