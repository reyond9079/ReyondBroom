# Game WAV profiles

- Quake and Quake II use mono 16-bit PCM at 22,050 Hz. The Quake retro
  profile uses mono 8-bit PCM at 11,025 Hz. Loop positions are emitted in
  the cue and LIST layout read by the original engines.
  [Quake loader](https://github.com/id-Software/Quake/blob/master/WinQuake/snd_mem.c)
  [Quake II loader](https://github.com/id-Software/Quake-2/blob/master/client/snd_mem.c)
- Quake III uses mono 16-bit PCM at 22,050 Hz. Loop exports bake the
  selected region as the whole file. Trigger-controlled loops on
  `target_speaker` require the OpenAL sound backend. Start ioquake3
  with `+set s_useOpenAL 1` and check that its console reports OpenAL
  initialization. The stock SDL mixer can keep playing the loop after
  the stop trigger.
  [Quake III loader](https://github.com/id-Software/Quake-III-Arena/blob/master/code/client/snd_mem.c)
- Half-Life uses mono 16-bit PCM at 22,050 Hz and includes cue loop
  markers for the Steam GoldSrc engine. A newly placed one-shot
  `ambient_generic` waits for a trigger. A newly placed looping emitter
  starts with the map.
  [Half-Life ambient_generic](https://github.com/ValveSoftware/halflife/blob/master/dlls/sound.cpp)
- FTE uses mono 16-bit PCM at 44,100 Hz. Preview loop settings remain in
  the source document.
- Authoring WAV uses stereo 24-bit PCM at 48 kHz.

These profiles describe the emitted file format. Actual in-engine
playback and emitter behavior must be qualified separately for each
target build. A Quake mod must precache a baked relative sound path in
its gamecode. The Studio does not add QuakeC or replace an archive.
