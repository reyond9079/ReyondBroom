# Use Procedural Sound Studio

Open **Studio** from **Sound editor**, or open an unpacked
`.rbsound` file from the Mod File Manager. Search the factory library
and choose a sound. Adjust its macros, render a preview and press
**Play**. The preview volume is independent of WAV output.

**Generate variations** uses the current sound and its locks. Select a
candidate and choose **Apply selected variation** to edit it. Save an
editable source with **Save sound**. **Bake WAV into mod** creates a
content-addressed resource and its manifest in the selected mod.

**Send to Timeline** adds a baked source and a clip to the existing
project. The Timeline action can be undone independently of changes in
Studio.

Save the source before importing a licensed local PCM WAV as a sample
layer. The importer stores a content-addressed copy in `assets/`. The
CLI can relocate the document and its dependencies together with
`rb-sound portable`.

After baking, copy the relative path or assign it to an existing
compatible emitter in the active map. **Export animation cue** creates
a separate event manifest for a mod's animation handler.
