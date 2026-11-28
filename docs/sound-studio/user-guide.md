# Use Procedural Sound Studio

Open **Assets → Procedural Sound Studio**, select **Studio** in
**Sound editor**, or open an unpacked
`.rbsound` file from the Mod File Manager. Search the factory library
and choose a sound. The waveform on each factory card shows the preset's
default render. Adjust its macros, render a preview and press
**Play**. The preview volume is independent of WAV output. Click the
waveform to seek, use the zoom slider to inspect the current region
and drag the loop handles to adjust the source loop. Open **Layer timeline**
and drag a layer to change its start time. Press Escape during the drag
to restore its original position.

**Generate variations** uses the current sound and its locks. Hover over
a candidate for its seed, peak and RMS. Use **Pin A** and **Pin B** to keep
the selected candidate or current sound. **Match audition levels** applies
to comparison playback. Select a candidate and choose
**Apply selected variation** to edit it. Save an
editable source with **Save sound**. **Bake WAV into mod** creates a
content-addressed resource and its manifest in the selected mod.

**Send to Timeline** adds a baked source and a clip to the existing
project. The Timeline action can be undone independently of changes in
Studio.

Save the source before importing a licensed local PCM WAV as a sample
layer. The importer stores a content-addressed copy in `assets/`. The
CLI can relocate the document and its dependencies together with
`rb-sound portable`.

If a sample is missing or has changed, choose **Relink sample** and
select the replacement WAV. Studio shows the previous and current
SHA-256 values. Render again before baking the edited sound. The layer
keeps its timing and settings, and Undo restores its previous link.

After baking, copy the relative path, assign it to a compatible
selected emitter or choose **Create → Sound emitter here** in the
viewport context menu. For a Quake III loop that starts or stops with
a trigger, enable OpenAL in the game. See
[game compatibility](game-compatibility.md) for the launch option.

**Export animation cue** writes a separate
event manifest. In the model editor, open **Animation audio cues**
and load the mod-relative manifest path to preview events during playback.
In-game animation triggers use the mod's animation handler.

## Play a baked sound in a Quake or FTE mod

Quake and FTE mods require gamecode to precache and play a baked sound.
Use the path relative to `sound/` in both calls. For example, a WAV at
`sound/rb/workshop/door.wav` uses `rb/workshop/door.wav` in QuakeC.

```c
void() RB_PrecacheWorkshopSounds =
{
    precache_sound("rb/workshop/door.wav");
};

void(entity emitter) RB_PlayWorkshopDoor =
{
    sound(emitter, CHAN_BODY, "rb/workshop/door.wav", 1, ATTN_NORM);
};
```

Call `RB_PrecacheWorkshopSounds` from `worldspawn`. Call
`RB_PlayWorkshopDoor` with the entity that emits the sound when your mod
opens the door or its animation crosses the exported cue. Replace the
example path with the path for your baked WAV.

For animation, bind the exported `model`, `clip` and event `id` to your
mod's handler. Fire the event on a forward crossing of `timeSeconds`.
On a loop, process the end of the outgoing cycle and the start of the
new cycle in playback order. Reset the cue cursor after a seek or scrub.
The `fixed` variant in the manifest names the WAV to precache and play.
