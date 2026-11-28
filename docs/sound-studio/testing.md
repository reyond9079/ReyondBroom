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

## Publish an already verified local candidate

Keep the tested candidate commit and archives intact. After G7 and G8, use
**Publish the verified Sound Studio candidate** on the protected `main`
branch. The workflow commit must be the candidate's direct child and can
change only the release workflows, their release inputs and transport script,
and this guide.
The signed evidence commit is a separate direct child of the candidate.
It contains `qa/rb-22/evidence`, including the two JSON decisions and their
detached signatures.

Make a staging ZIP from the three runtime archives, their source archives
and the six checksum sidecars:

```sh
python scripts/stage-sound-studio-release.py pack /path/to/package-directory \
  --output /path/to/rb22-bundle.zip --version VERSION --digest PACKAGE_SHA256
```

Put the bundle behind a short-lived direct HTTPS URL and set
`RB22_RELEASE_BUNDLE_URL` in the existing `rb23-release` GitHub environment.
Use a URL that returns HTTP 200 without a redirect. Dispatch the workflow
as the repository owner with the version, tested commit and signed evidence
commit. The read-only job verifies G0–G8 before fetching the bundle and
compares the recovered package set with the signed SHA-256.
The publish job rechecks the downloaded Actions artifact and applies
the protected tag to the tested commit. It validates the names and
SHA-256 reported by GitHub before making the draft prerelease public.
After publication, remove the staging bundle and its environment secret.

For alpha.39, the owner explicitly chose to publish the tested prerelease
before final listening. The owner-only alpha.39 workflow checks G0–G6, creates
the protected tag and draft for that exact commit, then compares the uploaded
assets against the recorded digests in a separate publish run. The ordinary
release workflow still requires both owner signatures.
