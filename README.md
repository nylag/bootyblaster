# BootyBlaster

A 16-pad drum synthesizer VST3 plugin built on the Steinberg VST3 SDK 3.8.1 (MIT) and VSTGUI.

Every pad is a complete synthesized drum voice, and every drum hit is made of two
independently generated layers: the **drum body oscillator** and the **transient
generator** that fires at the start of the hit.

## The 16 pads

- Pads map to MIDI notes **36–51** (pad 1 = note 36).
- The grid is laid out like a drum machine: **pad 1 is bottom-left, pad 16 is top-right**.
- **Click a pad to play it** and select it for editing; click height sets velocity.
  MIDI notes 36–51 trigger the same pads. (Pad clicks need the host to be
  processing audio, which most DAWs do while the editor is open.)
- Pads illuminate when triggered, whether from the mouse or from MIDI notes.
- **Cat pad faces**: each pad shows one of the six cat images in `resources/`,
  assigned round-robin (pad 1 = black cat, 2 = pink nose, 3 = peeking cat,
  4 = wide-eyed cat, 5 = staring cat, 6 = kitten, then repeating). The animated
  pads (3, 6, 9, 12 and 15) are static at rest and **play their animation once
  each time the pad is triggered**, returning to the rest frame afterwards.
  Retriggering a pad from MIDI while it is still lit restarts the animation from
  the first frame (the processor sends per-pad trigger counters to the editor).
- Velocity scales the hit; pads are one-shot and monophonic per pad, so a
  retrigger restarts that drum.
- The factory kit starts with a full set of drums (kick, snare, clap, hats,
  toms, rim, cowbell, shaker, crash, perc) and distinct parameters per pad.

## Per-pad voice

### Drum body
- Mip-mapped wavetable oscillator (2 048-sample tables, 8 band-limited mips)
- Shapes: **Sine, Triangle, Saw, Reverse Saw, Square**
- Pitch (20 Hz–2 kHz), pitch sweep (±48 semitones with a fast pitch envelope),
  decay (10–3000 ms) and level
- Exponential amp envelope, hard one-shot retrigger

### Transient (independent of the body)
- **Length exactly 0–100 ms**; 0 ms disables it completely
- Its **own wavetable oscillator** with its own pitch (50 Hz–16 kHz) and shape
  (Sine, Triangle, Saw, Reverse Saw, Square)
- **Noise generator** with selectable type: **White, Pink, Brown**
- **Noise / Oscillator mix**
- **Shaping**: tone filter (200 Hz → 18 kHz) plus progressive drive
- Level
- Own phase, noise state, filter state and envelope, so changing the body never
  alters the transient and the transient keeps sounding after the body decays

### Pad FX
- **Fold** – sine wavefolder that folds the waveform back on itself, with a
  dry/wet blend so 0 is an exact bypass
- **Crush** – hard-clip decimator: drive into a hard clip, sample & hold
  (1–64 samples) and bit-depth reduction (15–3 bits)

## Master

- **Master Volume**
- **Hot Sauce** – the big knob at the end of the chain: a two-pass sine
  wavefolder followed by an ultra limiter (instant attack, 120 ms release,
  −0.45 dBFS ceiling). It distorts by folding instead of clipping and pins the
  output to the ceiling, so turning it up fills the limit of destruction without
  ever exceeding it. 0 % is an exact bypass.
- Mod wheel (CC 1) controls Hot Sauce.

## Pad artwork

The cat images in `resources/` drive the pad faces:

- `face_*.png` are generated from the source cats (`blac cat.png`, `cathi.png`,
  `cat-kitty.gif`, `catlook.png`, `catstare.png`, `kitten.gif`) and packaged into
  the `.vst3` under `Contents/Resources/`. Each frame is 202×188 (2× the on-screen
  pad cell).
- Static cats become one 202×188 center-cropped face; the GIFs become sprite
  sheets whose frames are resampled to the editor's 50 ms timer (the 30 ms/89-frame
  cat becomes 53 frames ≈ 2.65 s, the 50 ms/10-frame kitten stays 10 frames = 0.5 s).
- Animated pads play once per trigger. Triggers come from mouse clicks (local) or
  from the read-only Pad Activity and Pad Triggers parameters the processor emits
  for MIDI/host playback; the four Pad Triggers parameters pack 4-bit per-pad
  trigger counters so retriggers are seen even while a pad is still lit (see
  `PadGrid` in `source/editor.cpp`).
- Regenerate the faces after changing an image or the grid size:

```powershell
powershell -ExecutionPolicy Bypass -File tools\convert_pad_assets.ps1
```

If a face bitmap is missing the pads fall back to the original plain colored cells.

## Build (Windows)

Prerequisites: CMake 3.25+, Visual Studio 2022 C++ toolchain, and a local
Steinberg VST3 SDK checkout (with VSTGUI). The SDK is **not** vendored in this
repository; by default it is expected next to this folder at `../external/vst3sdk`,
or pass `-DVST3SDK_PATH=<path>` to point somewhere else.

```powershell
& 'C:\Program Files\CMake\bin\cmake.exe' -S . -B build -G "Visual Studio 17 2022" -A x64 -DSMTG_CREATE_PLUGIN_LINK=0
& 'C:\Program Files\CMake\bin\cmake.exe' --build build --config Release --parallel 8
```

Outputs:

- `build\VST3\Release\BootyBlaster.vst3` – VST3 bundle (with `Contents\Resources\face_*.png`)
- `build\Release\bootyblaster_tests.exe` – offline DSP verification suite
- `build\Release\bootyblaster_processor_tests.exe` – processor-to-editor pad feedback checks
- `build\bin\Release\validator.exe` – Steinberg VST3 plug-in validator

Run verification:

```powershell
& '.\build\Release\bootyblaster_tests.exe'
& '.\build\Release\bootyblaster_processor_tests.exe'
& '.\build\bin\Release\validator.exe' '.\build\VST3\Release\BootyBlaster.vst3'
```

## Install

Copy `build\VST3\Release\BootyBlaster.vst3` into your VST3 folder. On Windows the
per-user folder is:

```
%LOCALAPPDATA%\Programs\Common\VST3\BootyBlaster.vst3
```
