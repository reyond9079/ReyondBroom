# RB-22 implementation status

This branch provides a development build. RB-22 remains open until the
technical gates and both owner approvals are complete.

- The published alpha.37 baseline passed the core Timeline suite, 28
  Linux desktop Timeline checks and the three baseline package checksum
  comparisons.
- The Studio suite exercised 6,400 factory renders on each of Windows
  and Linux. The extended runs checked 89,600 decoded WAV files per
  platform across two authoring rates and seven export profiles.
- A native editor journey exercised the preview, variation generation,
  document save and reopen, WAV export and a one-transaction send to
  Timeline. An extended journey covers replacement of a linked clip's
  immutable source and preservation of its trim and automation.
- Digital playback was captured in QuakeSpasm, Yamagi Quake II,
  ioquake3 with OpenArena assets, Steam GoldSrc Half-Life and FTE.
  The Half-Life fixture triggered the same 1 kHz WAV ten times. A
  separate GoldSrc fixture sustained a cue loop for almost 32 s and
  stopped on command. Quake II and Quake III with OpenAL also sustained
  loops for more than 30 s and stopped through map triggers. OpenAL
  is the supported Quake III backend for trigger-controlled loops.
- On `b96e7e6`, the three packaged builds passed startup checks. The
  Linux build passed an hour of Studio loop playback and 100 Studio
  open/close cycles. ASan and UBSan exercised the JSON, WAV, graph
  and manifest parsers for 60 minutes each. An optimized build
  rendered a 2 s fixture with eight layers in 58.2 ms p95 across
  100 measurements on the Intel Core Ultra 7 155H.
- The Studio exports a versioned animation cue for mod gamecode.
  The model editor can load the cue manifest and preview forward
  playback with per-event gain and pitch. Runtime animation handlers
  are mod-specific. Spatial audition can follow the viewport camera
  and one selected emitter, with attenuation approximated by the editor.
- New emitters can be placed at the viewport context position and undone
  in one transaction. Opening, saving, and recovery file writes use
  background jobs. The full usability and packaging gates remain open.
- These development results need to be reconciled with the complete
  runtime and reliability matrix on the frozen candidate. Human
  acceptance and separate publication approval apply after the
  technical gates pass for that candidate.
