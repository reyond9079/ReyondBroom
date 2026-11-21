# Procedural sound source

`.rbsound` is UTF-8 JSON. The current file requires
`kind=reyondbroom-procedural-sound`, `schemaVersion=1` and
`generatorVersion=1.0.0`. The seed is an unsigned 64-bit decimal
string. Stable identifiers use lowercase ASCII. The format schema is
in `native/soundstudio/rbsound.schema.json`. The compiler also checks
port types, topology, interval relationships, duplicate identifiers and
cross-document budgets. The editor opens an unrecognized schema or generator
version in a read-only source viewer. Rendering and saving require the
matching format version. Opening the viewer preserves the active document.

PCM samples referenced by a document must be WAV files inside the
document directory. Relocation requires keeping the relative path to
each dependency. The loader checks its SHA-256, rate, channels and
duration before rendering. Symlink and reparse point paths are rejected.

Saving a source writes a sibling temporary file and replaces the
destination. Replacing a valid source preserves the previous version as
`.rbsound.bak`. Recovery data is separate from Timeline recovery.
Baked WAV files have a JSON manifest with source and output hashes,
conversion parameters and measured signal levels.
