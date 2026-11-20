# Game WAV profiles

- Quake and Quake II use mono 16-bit PCM at 22,050 Hz. The Quake retro
  profile uses mono 8-bit PCM at 11,025 Hz. Loop positions are emitted in
  the cue and LIST layout read by the original engines.
  [Quake loader](https://github.com/id-Software/Quake/blob/master/WinQuake/snd_mem.c)
  [Quake II loader](https://github.com/id-Software/Quake-2/blob/master/client/snd_mem.c)
- Quake III uses mono 16-bit PCM at 22,050 Hz. Loop exports bake the
  selected region as the whole file, for use with the engine's emitter
  loop settings.
  [Quake III loader](https://github.com/id-Software/Quake-III-Arena/blob/master/code/client/snd_mem.c)
- Half-Life and FTE use mono 16-bit PCM with the rates specified by
  their profiles. Preview loops remain in the source document.
- Authoring WAV uses stereo 24-bit PCM at 48 kHz.

These profiles describe the emitted file format. Actual in-engine
playback and emitter behavior must be qualified separately for each
target build. A Quake mod must precache a baked relative sound path in
its gamecode. The Studio does not add QuakeC or replace an archive.
