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

The saw oscillator interpolates between harmonic tables that fit below
the render rate's guard band. The pulse and triangle use polyBLEP.
Oversampled saturation filters interpolation images before the nonlinear
stage and filters the higher harmonics before returning to the authoring
rate. The regression suite measures folded components against −50 dB
relative to the fundamental.
[Antialiasing oscillator reference](https://mac.kaist.ac.kr/pubs/ValimakiNamSmithAbel-taslp2010.pdf)
[Biquad filter reference](https://www.w3.org/TR/audio-eq-cookbook/)

The renderer applies an endpoint fade to one-shots. Loop crossfades
blend the tail into the beginning of the loop and advance the playback
start by the crossfade length. The meter uses a four-phase interpolated
peak estimate. Profile conversion applies a windowed-sinc low-pass
resampler, mono downmix where applicable and a final peak allowance
before integer quantization.
