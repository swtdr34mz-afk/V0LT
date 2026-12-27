# V0LT · SWTD AUDIO

**The Eurorack bridge for your audio interface.** V0LT turns the DC-coupled outputs of your interface into pitch CV,
gates, triggers, clock, reset, LFOs, envelopes and controller voltages for your modular, and it **calibrates them by
measuring**: it plays a few voltages into a VCO, listens to it on an input, and from then on every note lands in tune.
Spoken "volt", the 0 is a zero. Free, no account, no tracking.

![V0LT](docs/v0lt.png)

**Download:** [Releases](https://github.com/swtdr34mz-afk/V0LT/releases) ·
**Bugs & ideas:** [Discord](https://discord.gg/QEp8KqBcdG) · **Support:** [Ko-fi](https://ko-fi.com/swtdr34mz)

VST3 for Windows, macOS and Linux · AU on the Mac (with an installer) · LV2 on Linux · standalone app on the Mac and Linux.
Also in [P0RT4L](https://swtdr34mz-afk.github.io/#p0rt4l), the hub that installs and updates every SWTD AUDIO tool.

> **Only DC-coupled outputs, only into your modular.** A held voltage is DC. Never route V0LT to speakers,
> headphones or a mixer channel that feeds them. V0LT starts **SAFE** (every jack at 0 V) until you flip **ARM**.

## What you need

- An audio interface with **DC-coupled outputs** (an Expert Sleepers ES-8 or ES-9, most MOTU interfaces, several
  RME, PreSonus and UA models, the Komplete Audio 6 MK2 …). The interface's manual or a multimeter tells you.
- Cables from those outputs into the modular (for 6.35 mm line outputs: a 6.35 mm TS / TRS to 3.5 mm mono cable).
- For the calibration: any input of the interface, and a VCO whose sound you patch into it.

## Getting it running

V0LT loads as an **instrument** with eight outputs on four stereo buses (OUT 1-2, OUT 3-4, OUT 5-6, OUT 7-8) and one
input, **CAL IN**, which it only listens to while calibrating.

- **Ableton Live:** V0LT on a MIDI track. Its outputs show up as sub-outputs: make an audio track for each pair,
  *Audio From* = the V0LT track, *OUT 1-2* … , monitoring *In*, *Audio To* = your interface's DC-coupled outputs.
  For the calibration, add an audio track that records the VCO and send it to V0LT's side-chain (CAL IN).
- **Cubase / Nuendo:** an instrument track with V0LT; activate its outputs in the VST Instruments window and route
  them to the DC-coupled outputs in Audio Connections. CAL IN is V0LT's side-chain input.
- **Bitwig, Reaper, Studio One, Logic, FL Studio:** same idea - V0LT's outputs to the DC-coupled outputs (Logic:
  as a multi-output instrument), the VCO's audio into V0LT's side-chain for the calibration.
- **Standalone app** (Mac, Linux): *Options → Audio/MIDI settings*: choose the interface and switch on the outputs
  V0LT should use - OUT 1 … 8 land on the first eight outputs you switch on. Untick *Mute audio input* so V0LT
  hears the VCO. It opens its own MIDI port named **V0LT**: other apps play it like a device.

Then: **ARM**. The bar on top says *OUTPUTS LIVE*.

## The eight OUT modules

Each one: its display (the mode, the MIDI channel, the voice, the voltage right now), **MODE**, **CH**, **MUTE**,
three knobs **A B C** (the small windows beside them say what they do in this mode), a switch, **LEVEL** (green
above 0 V, red below, brighter the higher), **CAL** (green: calibrated) and the jack.

| Mode | A | B | C | Switch |
|---|---|---|---|---|
| **PITCH** 1 V/oct | glide | transpose ±24 | fine ±100 cents | TUNED (through the calibration) / 1 V/OCT |
| **GATE** | level 1-10 V | delay 0-50 ms | length (held, or 5 ms-2 s) | LEGATO / RETRIG |
| **TRIG** | level | delay | width 1-50 ms | all notes / ACCENTS only |
| **VELO** | range | curve | slew | HOLD / GATED |
| **MOD** | range | source: any CC, pitch bend, pressure | slew | 0..+V / -V..+V |
| **CLOCK** | level | 1 bar … 1/32, triplets, dotted, 24/48/96 PPQN | shift ±50 ms | 50 % / TRIG |
| **RESET** | level | RESET, RUN, BAR, 4 BARS | shift ±50 ms | START / + LOOPS |
| **LFO** | rate 8 bars … 1/32, triplets | sine, triangle, ramps, square, S&H, drift | depth | 0..+V / -V..+V |
| **ENV** | attack | decay & release | sustain | peak 8 V / 5 V |

**CH** chooses the MIDI channel (or all of them) and the voice: give two PITCH jacks voice 1 and voice 2 on the same
channel and chords are shared out between them (up to four voices). Gates and triggers can also wait for **one note
only** - eight drum triggers from one drum track.

Clocks, resets and LFOs follow your DAW's transport (loops and jumps included). In the standalone app they follow
MIDI clock coming in (BR41NROD, a drum machine), or V0LT's own clock: **RUN** at **TEMPO**.

## With BR41NROD and T0X1C

- **T0X1C** in your DAW: route its MIDI out to V0LT's track. The factory setup *T0X1C 4 TRACKS* puts tracks 1-4
  (channels 1-4) on pitch and gate pairs.
- **BR41NROD:** the standalone V0LT's MIDI port **V0LT** appears in BR41NROD as a device. Give it a tile, point
  zones at it, switch its clock on: your keyboard splits, arpeggiators and the master clock now play the modular.
  (Windows has no app-made MIDI ports: use a loopback driver such as loopMIDI, or run V0LT in your DAW.)

## Calibration

Interfaces make very different voltages (anything from about ±2 V to ±10 V at full scale), and every VCO tracks a
little differently. V0LT measures both:

1. Patch the jack (for instance OUT 1) into a VCO's **1 V/oct** input, and the VCO's output (saw, square or sine,
   no filter, no FM) into the input V0LT listens on.
2. **ARM**. In CALIBRATE, turn **JACK** to that jack, set **IN L / IN R**. The **SIGNAL** LED shows the VCO arrives.
3. **CALIBRATE.** V0LT steps through every volt the interface and the VCO reach (about 15 seconds), then holds the last
   one for two seconds - an AC-coupled output would let it sink, and V0LT tells you.

The display then shows the interface's full scale, and the VCO's tracking error at every volt. In **TUNED**, the
jack plays every note in tune (A4 = 440 Hz), through the measured points; in **1 V/OCT**, it puts out plain 1 V per
octave from the 0 V note (OUTPUT → 0 V NOTE), scaled by the measurement. Jacks you haven't calibrated use the
interface's full scale (OUTPUT → SCALE): *MEASURED* takes it from the calibrations, or set ±10 V, ±5 V or your own.

The calibrations belong to your rig, not to a project: every V0LT on the computer uses them (kept in the shared
*SWTD AUDIO* settings folder, *V0LT Calibration.txt*). **CLEAR** forgets one.

## Setups

The bar on top: ◀ ▶ and the list of setups. Eight factory setups (MONO VOICE, TWO VOICES, POLY 4, T0X1C 4 TRACKS,
DRUM TRIGGERS, CLOCK HUB, MODULATION, KEYBOARD SPLIT); **SAVE** keeps yours (*Documents/V0LT/Setups*). They are the
DAW's programs too. Everything is automatable; **right-click** any knob or switch for your DAW's menu (MIDI learn).

Click a module's name (OUT 1 … OUT 8, OUTPUT, CLOCK, CALIBRATE) to zoom it; ESC or a click beside it goes back.
The window opens as large as your screen allows the first time and keeps the size you leave it at.

## First start

- **macOS:** use the installer (.pkg): the plugins and the app go where they belong, no Terminal step. The
  standalone app asks once for the microphone (that is the audio input): allow it, or the calibration hears nothing.
- **Windows:** unzip, put *V0LT.vst3* into *C:\Program Files\Common Files\VST3*.
- **Linux:** *V0LT.vst3* into *~/.vst3*, *V0LT.lv2* into *~/.lv2*, or start the standalone *V0LT*.

## Building

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

JUCE 8 comes from GitHub (or `-DV0LT_JUCE_DIR=/path/to/JUCE`). The engine's tests need no JUCE:
`cmake -S tests -B build-tests && cmake --build build-tests && build-tests/core_tests`.
`-DV0LT_SNAPSHOT=ON` builds *V0ltShot*: pictures of the editor without a window, and the processor's self test
(`V0ltShot --selftest`), which runs a whole calibration against a simulated interface and VCO.

```
core/     the engine (MIDI to volts, voices, clocks), the pitch detector and the calibration - no JUCE
src/      the plugin: processor, editor, the panel and how its parts are rendered (src/ui)
tests/    the engine's tests
tools/    V0ltShot
```

## License

[MPL-2.0](LICENSE). Fonts: Barlow Condensed (SIL Open Font License, `fonts/`).
Unofficial and independent: V0LT is not affiliated with Expert Sleepers, MOTU or any other maker named here.
