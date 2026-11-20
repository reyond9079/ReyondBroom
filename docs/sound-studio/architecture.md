# Procedural Sound Studio architecture

RB-22 is developed on a local branch based on
`d792ecb685d29a057b715eeca7e0f5deaf29e276` (`v0.6.0-alpha.37`). The
specification referenced `78684071d3eadb00e1faa91426d6257ca66aade7`.
The rebase surface includes changes to the existing audio worker and
release validation planner. The timeline project format stays at v1.

The product plugin and the `rb-sound` CLI share the C++17 implementation
under `native/soundstudio/`. The document compiler resolves macro targets
before validating ports and sorting the graph. Each layer evaluates the
necessary graph nodes with its own state. Preview, variants and WAV
conversion run in an asynchronous job. Results carry a source revision.
Changes cancel in-flight rendering and discard results from superseded
revisions. The Timeline and Studio hand off the editor's existing RawAudio
channel. The Timeline imports an immutable baked file through its ordinary
source and clip transaction.

Development uses MinGW-w64 on Windows and GCC 13.3 in Ubuntu WSL.
The pinned editor dependencies are FTE
`f937b9d88f71fc4429db5fe56c6a98d922711b2e`, ImGui
`4806a1924ff6181180bf5e4b8b79ab4394118875` and Bullet
`2c204c49e56ed15ec5fcfa71d199ab6d6570b3f5`. Development builds of the
native plugin use `-ffp-contract=off`. The shipping baseline packages
for Windows, Linux and Linux SDL2 passed their published SHA-256 checks.
This identifies the baseline artifacts independently of the plugin builds.
