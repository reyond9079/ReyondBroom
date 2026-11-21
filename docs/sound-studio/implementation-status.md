# RB-22 implementation status

This branch provides a development build. RB-22 remains open until the
technical gates and both owner approvals are complete.

- The published alpha.37 baseline passed the core Timeline suite, 28
  Linux desktop Timeline checks and the three baseline package checksum
  comparisons.
- The Studio suite passed on Linux and Windows, including 6,400 factory
  renders per platform. The extended Linux run checked 89,600 decoded
  WAV files across two authoring sample rates and seven export profiles.
- A native editor journey exercised the preview, variation generation,
  document save and reopen, WAV export and a one-transaction send to
  Timeline. An extended journey covers replacement of a linked clip's
  immutable source and preservation of its trim and automation.
- Digital playback was captured in QuakeSpasm, Yamagi Quake II,
  ioquake3 with OpenArena assets, GoldSrc Half-Life and FTE. The
  Half-Life fixture triggered the same 1 kHz WAV from an
  `ambient_generic` three times. Full packaging, spatial, event and
  runtime matrices remain open.
- The short stress suite passed 10,000 constrained graph renders and
  1,000 pre-cancellation checks. A 2 s render with eight layers took
  75 ms p95 across 100 measurements on the Intel Core Ultra 7 155H.
  The timed fuzz and reliability qualification are separate gates.
- The Studio exports a versioned animation cue for mod gamecode.
  The model editor can load the cue manifest and preview forward
  playback with per-event gain and pitch. Runtime animation handlers
  are mod-specific. Spatial audition can follow the viewport camera
  and one selected emitter, with attenuation approximated by the editor.
- New emitters can be placed at the viewport context position and undone
  in one transaction. Opening, saving, and recovery file writes use
  background jobs. The full usability and packaging gates remain open.
- The human acceptance and separate publication approval in RB-22
  apply only after the technical gates have passed for a frozen
  candidate.
