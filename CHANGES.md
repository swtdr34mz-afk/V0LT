# V0LT – changes

The newest first. To release a new version: raise the number in VERSION and put its notes here under
"## <the new number>". After the merge into main the release is made by itself (build.yml), the
downloads are built into it, and the Discord post follows.

## Unreleased

## 1.4
- Closing the plugin window while a menu is open no longer risks a crash <!-- no-announce -->

## 1.3
- The window opens a little smaller the first time, so it leaves room for the DAW. The size you set yourself stays. <!-- no-announce -->

## 1.2
- Windows: the open window needs less CPU while knobs move, by automation or MIDI. It looks the same as before. <!-- no-announce -->
- While you drag the window's corner one picture is stretched, and drawn sharp again the moment you stop. <!-- no-announce -->

## 1.1
- Fix: knobs and the mouse wheel send the DAW one clean automation move each (no stuck touch, no jagged curve); trackpad scrolling no longer races; the phone remote keeps the order of quick moves. <!-- no-announce -->

## 1.0
- Version 1.0: version numbers are now the same scheme across all plugins. <!-- no-announce -->

## 0.3
- Windows: no longer needs the Visual C++ runtime installed – fixes the plugin not showing up in some DAWs (e.g. Ableton Live on Windows 10). <!-- no-announce -->

## 0.2.1
- New: a small Ko-fi button in front of SIZE. <!-- no-announce -->

## 0.2.0
- New look: dark glass panel with glowing dot-matrix headings, ring knobs and lit jacks, the same style as C0PYC4T and HERZRASEN.

## 0.1.1
<!-- no-announce -->
Mac: the installer now puts the VST3 into VST3/SWTDR34MZ, next to the other swtdr34mz plugins, and removes an older copy lying directly in VST3.

## 0.1.0
The first V0LT: MIDI to control voltages through your audio interface's DC-coupled outputs, calibrated by measuring.
- Eight jacks, each one PITCH (1 V/oct), GATE, TRIG, VELO, MOD (any CC, pitch bend or pressure), CLOCK, RESET, LFO or ENV, with three knobs and a switch that change with the mode.
- Any MIDI channel (or all), up to four voices per channel shared out between the jacks, or one note per jack for drum triggers.
- Gates with delay, fixed length and retrigger; triggers on every note or on accents only; glide, transpose and fine tune; slew on velocity and controllers.
- Clocks from 1 bar to 96 PPQN with triplets and dotted values, reset, run and bar pulses, each with a shift of ±50 ms; LFOs locked to the tempo; envelopes from the voice's gate.
- Follows your DAW's transport (loops and jumps too), MIDI clock coming in, or its own clock (RUN, TEMPO).
- CALIBRATE: V0LT plays a few voltages into a VCO and listens to its pitch: it measures the interface's real full scale and how the VCO tracks, so TUNED plays every note in tune. It checks the output holds DC, and tells you plainly what went wrong.
- Starts SAFE (every jack at 0 V) until you flip ARM.
- The standalone app opens its own MIDI port "V0LT": BR41NROD and other apps play it like a device.
- 8 factory setups, your own setups, everything automatable; right-click a knob for MIDI learn.
- The look: a Eurorack case - eight modules with their patch cables in, a SYSTEM module beside them; section zoom, the window keeps its size.
- VST3 for Windows, the Mac and Linux, AU, LV2, the standalone app on the Mac and Linux; a Mac installer (.pkg).
