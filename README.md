<h1 align="center">NAM Loader</h1>

<p align="center"><b>Neural Amp Modeler captures on the Valeton GP-5, each with its own cab IR, noise gate and EQ.</b></p>

<p align="center">
  <a href="https://github.com/OpenGP5/NAM-Loader/releases/latest"><img alt="Version 1.5.0" src="https://img.shields.io/badge/version-1.5.0-3cc0c1?style=flat-square"></a>
  <a href="https://github.com/OpenGP5/OpenGP5"><img alt="Built on OpenGP5 1.1.0" src="https://img.shields.io/badge/built%20on-OpenGP5%201.1.0-5b6b7b?style=flat-square"></a>
  <a href="LICENSE"><img alt="Licence: MIT" src="https://img.shields.io/badge/licence-MIT-3ee8b5?style=flat-square"></a>
</p>

<p align="center">
  <a href="https://opengp5.github.io/docs/firmwares/nam-loader/"><b>User guide</b></a> ·
  <a href="https://github.com/OpenGP5/NAM-Loader/releases/latest"><b>Download</b></a> ·
  <a href="https://github.com/OpenGP5/NAM-Loader/issues">Report a problem</a>
</p>

---

NAM Loader plays [Neural Amp Modeler](https://github.com/sdatkinson/neural-amp-modeler) A2 captures on the pedal
itself, at 48 kHz, the rate captures are trained at. It holds **30 captures** and **12 cab IRs**. Any capture can
play any IR, or none, and each capture keeps its own IR choice, input and output level, noise gate and 3-band EQ.

The pedal runs the capture's own network, every layer and every weight, unchanged. It's computed in fixed point
(16-bit weights, a 32-bit signal through the network), because the pedal's processors are too slow at floating
point to run it in real time. The result is about 65 dB from NAM's own floating-point output on guitar.

<p align="center"><img src="docs/screens.webp" alt="The pedal's screen: the capture Crunch playing (slot 1 of 30), and the TONE page with input, gate, bass and mid" width="640"></p>

> [!NOTE]
> **Before you flash.** Flashing custom firmware can go wrong. Read
> [Before you flash](https://opengp5.github.io/docs/get-started/safety/) first. Installing NAM Loader over another
> firmware wipes that firmware's presets and files: back them up first.

## This fork

Daanikus's fork of [OpenGP5/NAM-Loader](https://github.com/OpenGP5/NAM-Loader): the same firmware with the screen
restyled in the Rebirth to Ruin design system (near-black, a pink to violet gradient, cut corners, a faint grid; Bebas
Neue and Rajdhani, both SIL OFL 1.1, in `nds32/fonts/`). It adds a power-on screen, the IR and preset under the capture's
name, the capture under the IR's, the preset's number boxed on the PRESET page, a bar for the value being adjusted on
the TONE page, and its own tuner screen (through `fw_tuner_draw`, a small OpenGP5 patch in `opengp5-patches/`).
Sound is unchanged. One control differs: the **Foot switch** setting (Launchpad, or `gp5_link.py set Foot_switch 1`)
is **Instant** by default, so a press loads the next saved preset as the switch goes down and a hold does nothing (no
tuner, no bypass). **Hold for tuner** brings back upstream's tap on release and hold for the tuner and bypass.

- **Build:** `./build.sh` applies the patch, then builds as below. Or take `GP-5_nam-loader.bin` from the latest run of
  the **build** workflow (Actions), and flash it with Launchpad (**Your own file**).
- **See the screens without a pedal:** `opengp5-patches/apply.sh`, then
  `python3 opengp5/tools/simulate.py . --script sim/screens-rtr.txt --seconds 16.5 --shots build/screens`.
- **Upstream:** the **sync-upstream** workflow opens a pull request when OpenGP5/NAM-Loader's main moves on.

## Install

- **With [OpenGP5 Launchpad](https://github.com/OpenGP5/Launchpad):** it comes with NAM Loader. Open **Flash**,
  choose NAM Loader, and flash. Launchpad is also how you put captures and IRs on the pedal.
- **From a release:** download `GP-5_nam-loader.bin` (up to 1.3.1: `GP-5_nam-player.bin`) from [Releases](https://github.com/OpenGP5/NAM-Loader/releases/latest)
  and flash it with Launchpad (**Your own file**) or from the command line:
  ```bash
  python3 opengp5/tools/gp5tool.py flash GP-5_nam-loader.bin --sections all
  ```

Updating from an earlier NAM Loader keeps your captures, IRs and settings.

## Controls

The screen has three pages: **NAM** shows the capture playing, **CAB** shows its IR and **PRESET** the preset loaded.
Three dots in the header show which page you're on.

| Control | Does |
|---|---|
| **Turn PARA** | Switch between the NAM, CAB and PRESET pages. In a list: move through it |
| **Push PARA** | On NAM: the 30 capture slots. On CAB: the IRs, with NONE. On PRESET: the 8 presets. In a list: load the highlighted one |
| **Hold PARA** | The TONE page of the capture playing: input level, gate, bass, mid, treble and output level. In the presets: save the sound into the highlighted one |
| **Foot switch** | Tap: the next preset |
| **Hold the foot switch** (0.5 s) | Bypass, with the tuner on the screen; press the foot switch or PARA to end it |
| **Volume knob** | Output level |

### Presets

A preset is a capture with its IR (or none) and its own gate, EQ and levels, so one capture can be in several
presets with different IRs or settings. There are 8. Save one on the pedal (PRESET page, push PARA, turn to a slot,
hold PARA) or in Launchpad's Tones page, where you can also rename them. A tap of the foot switch loads the next saved
preset; `P3*` in the header means the sound has changed since P3 was loaded.

While bypassed, the pedal shows its tuner and plays your guitar dry. In Launchpad (Tones, Presets) you can mute it
instead, to tune quietly.

While you browse a list, the capture playing keeps playing; after 5 seconds without turning, the list closes. The
pedal remembers which capture was playing when you power it off.

## Captures and IRs

<p align="center"><img src="docs/launchpad-tones.webp" alt="OpenGP5 Launchpad's Tones page: seven captures, each with its IR, and one capture's input level, gate and EQ knobs" width="820"></p>

Use [Launchpad's Tones page](https://opengp5.github.io/docs/launchpad/tones/): drop a `.nam` file and it's converted
and written into a slot. Cab IRs (`.wav`) go in the same way. With no captures on the pedal, it plays its built-in
demo capture.

- **Captures** must be **A2** (NAM Loader runs their A2-Lite part). Older A1 captures can't be played.
- **Calibrate** (optional, on by default): a capture that records its input level gets matching input gain, so
  it's driven as hard as the original gear. The pedal's input is +7.1 dBu at full scale.
- **Normalize** (optional, on by default): every capture is set to the same loudness. Without it, captures can
  differ by 30 dB or more. Only the capture's input and output gain change, never the network.
- **Cab IRs** add a speaker cabinet to a capture of an amp alone (a "DI" capture). Each is 1,024 samples at 48 kHz
  (21 ms); Launchpad resamples and trims any `.wav`. If the processor ever runs short of time, the IR switches
  itself off rather than interrupting the sound.

## What's new

| Version | Changes |
|---|---|
| 1.5.0 | On OpenGP5 1.1: 8 presets (capture, IR and tone), a tap of the foot switch steps through them; hold it to bypass, with the tuner shown and the guitar dry or muted |
| 1.4.0 | On OpenGP5 1.0: USB audio (record and play through the pedal); an input and an output level for each capture; IRs as loud as captures without one (Launchpad 0.4.0) |
| 1.3.1 | Launchpad can switch the capture playing (*Play on the pedal*) |
| 1.3.0 | 30 captures and 12 IRs, chosen independently; the NAM and CAB pages |
| 1.2.0 | A noise gate and a 3-band EQ for each capture |
| 1.1.0 | Cab IRs, 48 kHz, Calibrate and Normalize |
| 1.0.0 | First release: 12 capture slots |

Captures added before 1.1 don't have Calibrate and Normalize applied: send them again from Launchpad to get them.

## Build from source

You need what [OpenGP5 needs](https://opengp5.github.io/docs/platform/setup/): Python 3, and Docker Desktop on
macOS or the 32-bit C library on Linux and WSL.

```bash
git clone --recursive https://github.com/OpenGP5/NAM-Loader.git
cd NAM-Loader
opengp5/release/setup-toolchain.sh      # once: the two compilers, into opengp5/fw-build/
./build.sh                              # -> build/GP-5_nam-loader.bin
python3 opengp5/tools/gp5tool.py flash build/GP-5_nam-loader.bin --sections all
```

To rebuild the built-in capture:

```bash
python3 tools/a2r_export.py A2.nam synth default_capture.inc --name "NAM A2 demo"
```

`synth` is a made-up calibration signal (`tools/calib_synth.py`) used to find each layer's range, in place of
NAM's own input recording.

## How it's made

The model is split across both of the pedal's processors: the DSP runs the first layers, the control processor
(at 320 MHz) the rest, the output and the cab IR.

| File | What |
|---|---|
| `kernel/a2r.c`, `a2r.h` | The A2-Lite network in fixed point with a 32-bit residual stream; builds for the control processor, the DSP and the computer |
| `kernel/a2r_blob.c`, `a2r_blob.h` | The capture file format: the quantized weights, their scales and the name |
| `split.h` | Where the model is split, the sizes of the capture and IR banks, and the audio link's words |
| `pack24.h` | The DSP's results packed as 24-bit block floating point, so they fit the audio link at 48 kHz |
| `nds32/a2.c` | The control processor's layers, the output and the cab IR; the capture and IR banks, and switching between them |
| `nds32/firmware.c` | The controls, the screen (NAM and CAB pages, the lists, TONE), and each capture's gate, EQ and IR |
| `dsp/firmware.h` | The DSP's layers, the bypass and the dry signal |
| `tone.h` | The noise gate and the 3-band EQ, in fixed point |
| `cab/cabq.h` | The cab IR: a fixed-point partitioned FFT convolver |
| `firmware.json`, `params.h` | Who it is (OpenGP5 1.0) and its parameters: cab IR, taps, gate, bass, mid, treble, the IR chosen, the capture playing, output and input level |
| `default_capture.inc` | The built-in capture (see `CAPTURE-LICENSE.txt`) |
| `tools/a2r_export.py` | Converts a `.nam` file into a capture file, with Calibrate and Normalize (`--no-calibration`, `--no-level`); needs numpy and soundfile |
| `tools/make_cab.py` | Converts a `.wav` IR into a cab file (the older float format, which the pedal still plays); needs numpy, soundfile and scipy |
| `opengp5/` | The platform, a git submodule pinned to a tested release (1.1.0) |

## Licence

MIT (`LICENSE`). The built-in capture is NeuralAmpModelerCore's example A2 model, MIT (`CAPTURE-LICENSE.txt`).

Not affiliated with or endorsed by Valeton or the Neural Amp Modeler project. "Valeton" and "GP-5" are Valeton's
trademarks, used only to say which pedal this runs on.
