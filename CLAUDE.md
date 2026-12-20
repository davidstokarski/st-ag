# ST AG — guide for agents

ST AG is the acoustic guitar plug-in of the ST family: source switch (plugged in / mic'd up), virtual microphones for a pickup, and ten
effects as cards in any order. Built on the shared module in `../st-shell` (https://github.com/davidstokarski/st-shell).

**It needs st-shell's branch `claude/silk-redesign` (the silk style) until that is merged into main.** CMake stops with a message on an
older shell; pass `-DST_SHELL_DIR=<a checkout of that branch>`.

Read first: [docs/SPEC.md](docs/SPEC.md) (what is built, where everything is, the rules), the pictures in `docs/design`, then the shell's
`CLAUDE.md`, `docs/DESIGN.md` ("Silk style") and `docs/ARCHITECTURE.md`.

- Parameters: `Source/Params.*`. IDs, ranges and the order of choices are permanent.
- `Source/dsp/Settings.h` is what the engine is told, `Source/dsp/Engine.*` the chain; each part has its header as contract. The displays
  draw with the static functions in those headers, so they must follow what is really heard (tests compare them).
- The EQ has two layers that always both apply: the analyzed profile and the manual bands on top of it.
- What was learned (EQ analysis, noise) belongs to the session (`uiState`), never to a preset.
- Never mention other companies' products, presets or artwork, in code, comments, docs or tests. Microphones: type and number only.

Build and verify:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSTAG_BUILD_TESTS=ON -DST_COPY_AFTER_BUILD=OFF -DCMAKE_OSX_ARCHITECTURES=arm64 -DST_SHELL_DIR=<silk checkout>
cmake --build build --target StAgPluginTests
```

- `StAgPluginTests [--list] [--only a,b]`: every `tests/*.cpp` registers its suites (`tests/Harness.h`). `tests/Guitar.h` is the test guitar.
- `StAgPluginTests --snapshot <dir> [--shot <text>]` renders window states at 2x. Look at them next to `docs/design`.
- `auval -v aufx Stag StAu`. The plug-in code is `Stag`, the bundle id `com.staudio.stag`: permanent.
