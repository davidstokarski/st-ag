# ST AG: what it is and how it is built

An all-in-one plug-in for acoustic guitar: say whether the guitar is plugged in or mic'd up, put virtual microphones in front of
a pickup, and shape the sound with ten effects in any order. Design approved by David on 2026-12-20: `docs/design/1A` to `1G`
(2000 x 1273 px; **1 design pixel = 1 / 0.55 picture pixels**, the window is 1100 x 700). The pictures decide; where this
text and a picture disagree, the picture wins.

Never mention other companies, their products or their presets: not in code, comments, docs, tests, names or commit messages.
The microphones are called by type and number only (`micName`).

## Rules that hold everywhere
- Read `../st-shell/CLAUDE.md`, and for anything on screen `../st-shell/docs/DESIGN.md` ("Silk style") and `docs/COMPONENTS.md` there.
- Two hues (`ui/Style.*`): warm white = what you set and what you hear, purple (`style::liveColour()`) = what the plug-in does
  and the active tab / the chosen mic. `Theme::danger` only for clipping. No hard-coded colours or fonts, no text in capitals.
- Sentence-case labels, few of them. Nothing pops: things ease with the frame's `dt`. Repaint only what changed. A frame of the
  whole window stays under 10 ms at 2x.
- Speeds of drags and the wheel come from the shell's `Gestures.h`, none of our own. Handles in the displays stay under the pointer.
- Gestures of the family on every control: drag, Shift = fine, double-click types a value, Cmd-click (Ctrl on Windows) or
  Alt-click resets, wheel nudges, right-click menu (`DragControl`, `st::Knob` have them). Every control has a tooltip.
- Audio thread: no allocation, locks, logging, files. Chunks of at most `kMaxChunk` (64) samples, always two channels. Anything
  that glides is smoothed. Works at 44.1 to 192 kHz, with the same sound.
- An effect that is off, or on with its amount at 0, gives back its input bit for bit (after a short fade) and costs next to
  nothing. A new instance changes nothing ("processor: a new instance changes nothing").
- Parameter IDs, ranges and the order of choices in `Params.*` are fixed. So are `dsp/Settings.h`, `dsp/Engine.*`, `Guitar.h`.

## Sound
`dsp/Engine.h` has the signal flow, each header in `dsp/` is the contract of its part. Levels: a plugged-in guitar peaks around
-12 to -6 dBFS.

| Part | Made from | Notes |
|---|---|---|
| De-Noise | ST DN `Denoiser` (strength = amount) | learned noise goes into the session; Listen = what is taken away |
| Compress, Limiter | ST Vox `Compressor` (Opto, FET, Multi -> Smooth, Punch, Multi), `Limiter` | Style leans attack and release: strum slower, pick faster |
| Saturate | ST Vox `Saturation` without the tube stage of the compressor | drive 0 = untouched; mix 100 % by default |
| Widen | new | Natural: the sum L+R stays exactly the input's; Doubled: a second take, mono-safe down to -3 dB |
| Chorus, Delay, Reverb | ST Vox `Modulation` (chorus), `VocalDelay` (Analog, Tape, plus a clean one), `VocalReverb` (Ambience -> Room, Plate, Hall) | inserts with Mix, ducking by their own input |
| EQ, manual | ST EQ `Engine` in zero latency: bands, dynamics, depth, `SpectralDynamics` | 8 bands, no linear / natural phase, no character, no side chain |
| EQ, profile | ST Vox `Shape` (analysis, inverse of the bell matrix) | 26 bands, Smooth evens the curve out, Blend scales it, level-matched |
| Virtual Mics | new | one stereo impulse response for both mics and the pickup, zero latency, see the header |
| Body, Squeak, Tuner | new | see the headers |

Profile and manual bands both apply, the bands on top of the profile. Their lights (`prof_on`, `man_on`) turn one layer off,
the card's switch (`eq_on`) both.

## Window (design pixels)
- Header 0..44 (shell). Strip 44..138. Body 138..668. Footer 668..700.
- **Strip** (1A): Input meter and knob | divider x 132 | source switch (vertical, 14 x 32, at x 148) with the small plug and mic
  drawings beside it, no words | Virtual Mics card x 199..429, y 57..128 | divider 440 | Guitar: shape, strings, style as dark pills,
  x 457..606 | divider 622 | Tuner x 639..774 | divider 790 | Limiter knob, switch, reduction meter | divider 975 | Output knob and meter.
  - The source switch is small and quiet. The plug is only the plug, no cable.
  - Virtual Mics card: title, switch (`vm_on`), both mics with drawing, name and place. A click opens / closes the mic view; open it
    is purple with the arrow up (1E). Mic'd up: dim, no clicks (1G).
- **Effects** (1A): display 138..668 (its curves live in the upper 327 px), over it the row of cards: bottom edge at y 649, closed cards
  174 high, the open EQ card 371 x 206, margins 15, gaps 5.5. The closed cards share what is left, so the row always fills the window.
  - Closed card: name, small switch, live picture, label and value of the one control. Click = open, drag = move.
  - Open card of another effect: the same height as the EQ's, as wide as its controls need (name, switch, picture, main control, the
    rest in columns of `FillSlider`s, choices and switches).
- **EQ display** (1A, 1D): spectrum before (thin line) and after (filled, threads), purple layer = profile, warm white line = sum of
  profile and bands = what is heard, handles on that line. In Profile the purple layer is strong with threads and the raw match as a
  thin line, the manual line and its handles are dimmed but stay. In Manual the profile is a quiet layer. Dynamics of the selected
  band: the range as a dotted line with its small arrows, the live line moves.
- **EQ tile**: tabs Profile | Manual, each with a small light (filled = the layer is on, ring = off or not analyzed yet).
  Profile not analyzed: 1B. Listening: 1C. Done: 1D (eight profiles with their curve, "Your guitar: Analyzed x", Blend, Smooth).
  Manual: 1A (band arrows and number, frequency, Q, frequency scale with Q grips, Gain dial with the dynamic range as its outer ring,
  threshold (by hand when dragged, turned or typed, its reset is Auto) with Auto, Attack, Release, Density, the five small buttons dynamics on / spectral / tilt / listen to the trigger /
  clear, Depth, shape, placement, scale, band on / solo / split / delete).
- **Mic view** (1E, 1F): "Effects" back button, guitar drawn from rings (`guitar::outline`), six strings that move with the sound, both
  mics to drag with name, place (`guitar::placeName`) and distance; the chosen one purple with its rings. Panel right x 860..1083,
  y 150..510: tabs Strings | Body, model, character, switch, curve in place, Distance, Angle, Level, Pan, Pickup-Mics slider, Align phase
  with the time it takes out. Eight mic cards y 532..650: name, character, drawing, curve; tags show where a mic is used; a click puts
  that microphone into the chosen place.
- `ui/ViewState.h` holds what is shown (open card, tab, band, mic); nobody keeps a copy.
