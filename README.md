# ST AG

Everything an acoustic guitar needs in one window: say if it is plugged in or mic'd up, put virtual microphones in front of a
pickup, and shape the sound with ten effects in any order. It is part of the ST family, built on [st-shell](https://github.com/davidstokarski/st-shell):
the same header, presets, A/B, undo, multiview and design language as [ST EQ](https://github.com/davidstokarski/st-eq),
[ST Comp](https://github.com/davidstokarski/st-comp), [ST Sat](https://github.com/davidstokarski/st-sat) and
[ST Vox](https://github.com/davidstokarski/st-vox).

![ST AG](docs/screenshot.png)

**Download (macOS 11 or later, Apple Silicon + Intel):**
[ST-AG-macOS.zip](https://github.com/davidstokarski/st-ag/releases/latest/download/ST-AG-macOS.zip).
Copy `ST AG.vst3` to `~/Library/Audio/Plug-Ins/VST3/` and `ST AG.component` to `~/Library/Audio/Plug-Ins/Components/`.
The same folders in `/Library`, for every user of the Mac, work too.
The builds are ad-hoc signed. If macOS blocks them, run
`sudo find /Library/Audio/Plug-Ins ~/Library/Audio/Plug-Ins -name "ST AG.*" -exec xattr -dr com.apple.quarantine {} +`.
It asks for your Mac password, which stays invisible while you type.

**Download (Windows, 64-bit):**
[ST-AG-Windows.zip](https://github.com/davidstokarski/st-ag/releases/latest/download/ST-AG-Windows.zip).
On Windows (64-bit, VST3), extract the zip and run `Install.cmd`, or copy `ST AG.vst3` to
`C:\Program Files\Common Files\VST3\`. The builds aren't code-signed yet: if Windows warns you, choose More info, then Run anyway.

**Download (Linux, 64-bit):**
[ST-AG-Linux.tar.gz](https://github.com/davidstokarski/st-ag/releases/latest/download/ST-AG-Linux.tar.gz).
On Linux (64-bit Intel / AMD, VST3; Ubuntu 22.04, Debian 12, Fedora 36 or newer), extract the archive and run `./install.sh`,
or copy `ST AG.vst3` to `~/.vst3/`.

## Quick start

1. Put ST AG on the guitar track. A new instance changes nothing.
2. At the top left, say how it was recorded: plugged in, or mic'd up. **Virtual Mics** only work on a plugged-in guitar.
3. Set your guitar's shape, strings and playing style: the virtual mics and the effects adapt to them.
4. Try a preset from **Start Here**, or switch effects on one by one. Click a card to open it, drag it to change the order.

## Virtual mics

Two microphones in front of the pickup, one on the strings and one on the body. Drag them on the picture of the guitar, choose
between eight microphone types, and set distance, angle, level and pan. **Align phase** takes out the time between the
two, and the slider blends the mics with the pickup. No latency.

## Effects

| Card | What it does |
|---|---|
| **De-Noise** | Takes hiss and hum out between and under the notes, as in [ST DN](https://github.com/davidstokarski/st-dn). |
| **Squeak** | Turns down finger noise on the strings, only while it sounds. |
| **Body** | Brings back the wood a pickup leaves out, with **Size**, **Warmth** and **Tame Boom**. |
| **EQ** | **Profile** listens to your guitar and matches it to one of eight profiles; **Blend** and **Smooth** set how closely. **Manual** has eight bands with dynamics and depth on top of it. |
| **Compress** | Smooth, Punch or Multi. |
| **Saturate** | Tape and Tube (analog models: loud highs give way first on tape, tube grows even harmonics into the note) or Edge (firm). |
| **Widen** | A wider guitar that holds up in mono. |
| **Chorus**, **Delay**, **Reverb** | Delay: Analog, Tape or Clean. Reverb: Room, Plate or Hall. Delay and reverb can duck while you play. |

An effect that is off gives back its input bit for bit. A **tuner** and an output **limiter** are built in.

Gestures, as everywhere in the family: drag or use the wheel to change, hold Shift for fine steps with both, double-click to type a
value, Cmd-click (Ctrl-click on Windows and Linux) to reset, right-click for the menu. While a knob or a number turns the pointer is
hidden; afterwards it is back where the drag began.

In the EQ's display, drag a dot for frequency and gain (Alt holds to one axis); the wheel over it sets Q, with Cmd the gain, with Alt
the dynamic range (which makes the band dynamic, as the ring around the Gain dial does), and over a cut its slope. **Shift-Cmd-click**
(Shift-Ctrl-click on Windows and Linux) **inverts the gain**: boost to find the spot, then turn it into the same cut. A band that
becomes dynamic begins with a range of 1 dB; pull its arrows, or the ring around the Gain dial, for more. The threshold finds its own
level until you drag it, turn the wheel over it or double-click it to type one; Cmd-click it, or click the **A** above it, and it does
so again.

## Build & test

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSTAG_BUILD_TESTS=ON && cmake --build build
./build/tests/StAgPluginTests_artefacts/Release/StAgPluginTests                          # every test
./build/tests/StAgPluginTests_artefacts/Release/StAgPluginTests --snapshot /tmp/stag     # pictures of the window
auval -v aufx Stag StAu
```

Uses `../st-shell` when it is checked out next to this repo, otherwise fetches it. Windows and Linux builds run on GitHub
(`.github/workflows`). Release: `scripts/release.sh`. How it is built: [docs/SPEC.md](docs/SPEC.md).

## License

Copyright © 2026 David Stokarski. ST AG is free software under the
[GNU Affero General Public License, version 3](LICENSE) (`AGPL-3.0-only`), and so is every version published before the
license was added. Use it, change it and share it: whoever gets a copy from you, changed or not, gets the same
license and the source code. There is no warranty.

The license does not cover the names "ST AG" and "Stokarski Studios" or the ST logo (its section 7e). Pass on unchanged
copies under them, but give a changed version a name and a logo of its own.

Built on [ST Shell](https://github.com/davidstokarski/st-shell) and [JUCE](https://juce.com) (both AGPL-3.0). All licenses of
parts by others:
[THIRD-PARTY-LICENSES.txt](https://github.com/davidstokarski/st-shell/blob/main/resources/licenses/THIRD-PARTY-LICENSES.txt).
