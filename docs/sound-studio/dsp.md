# DSP

Authoring renders at 48 kHz or 44.1 kHz in interleaved stereo float. Each
layer has a sample-frame offset, duration, gain and equal-power pan.
Nodes can carry audio or bounded modulation. A document cannot contain
cyclic routing. A compiled layer evaluates only the ancestors of its
output node.

The renderer uses PCG32. A node's stream is derived from its stable ID,
the generator version and the document seed, or the stored node seed for
a locked node. Variation streams derive from candidate and retry
indices. Quantization uses a separate, profile-dependent TPDF stream.

The renderer applies an endpoint fade to one-shots. Loop crossfades
blend the tail into the beginning of the loop and advance the playback
start by the crossfade length. The meter uses a four-phase interpolated
peak estimate. Profile conversion applies a windowed-sinc low-pass
resampler, mono downmix where applicable and a final peak allowance
before integer quantization.
