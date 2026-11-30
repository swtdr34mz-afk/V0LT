/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
/* V0LT - what the eight jacks can do, and what each of their three knobs and the switch mean in every mode.
 * No JUCE here: the engine and its tests use it, the plugin's parameters and the panel's labels too. */
#pragma once
#include <cstdint>
#include <string>

namespace volt
{
constexpr int NJ = 8;            /* the jacks: the plugin's outputs 1..8 */
constexpr int NV = 4;            /* voices per MIDI channel */

enum Mode { M_OFF, M_PITCH, M_GATE, M_TRIG, M_VELO, M_MOD, M_CLOCK, M_RESET, M_LFO, M_ENV, NMODE };
const char *modeName(int m);     /* "PITCH" ... */
const char *modeLong(int m);     /* one line: what the jack puts out */

/* the knobs' lists (stepped knobs) */
constexpr int NDIV = 13;         /* CLOCK: its division */
const char *divName(int i);
double divPerQuarter(int i);     /* pulses per quarter note */
constexpr int NRESET = 4;        /* RESET: RESET (a pulse on start), RUN (high while playing), BAR, 4 BARS */
const char *resetName(int i);
constexpr int NLFORATE = 12;
const char *lfoRateName(int i);
double lfoQuarters(int i);       /* one cycle, in quarter notes */
constexpr int NSHAPE = 7;        /* SINE TRI RAMP SAW SQUARE S&H DRIFT */
const char *shapeName(int i);
constexpr int NSOURCE = 130;     /* MOD: CC 0..127, 128 pitch bend, 129 channel pressure */
std::string sourceName(int i);

/* the channel / voice selector of a jack: 0..3 the voices 1..4; 4 + n: only note n (a drum's trigger) */
constexpr int NSEL = NV + 128;
std::string selName(int i);
std::string noteName(int n);     /* C4 = 60 */

/* how a knob of a mode is shown: its name, and its value for the knob at 0..1 (the label under it) */
struct KnobText {
    std::string name, value;
};
KnobText knobText(int mode, int knob, float v);
/* the switch: its two positions' names (up, down) */
const char *switchUp(int mode);
const char *switchDown(int mode);
/* a stepped knob in this mode: its number of positions (0: continuous) */
int knobSteps(int mode, int knob);
/* each mode's knobs where they start (a mode chosen anew) */
float knobDefault(int mode, int knob);

/* the knobs as numbers */
float gateLevel(float a);        /* 1..10 V */
float delayMs(float b);          /* 0..50 ms */
float lengthMs(float c);         /* 0: as long as the note; else 5..2000 ms */
float widthMs(float c);          /* 1..50 ms */
float rangeV(float a);           /* 1..10 V */
float slewMs(float c);           /* 0..2000 ms */
float glideMs(float a);          /* 0..2000 ms */
float transposeSemis(float b);   /* -24..+24 */
float fineCents(float c);        /* -100..+100 */
float shiftMs(float c);          /* -50..+50 */
float curveOf(float b);          /* -1..+1 */
float envTimeMs(float v);        /* 1..10000 ms */
float depthV(float c);           /* 0..10 V */
int stepOf(float v, int steps);

/* interface scales the menu offers: volts at digital full scale */
constexpr int NIFACE = 4;        /* AUTO (measured), 10 V, 5 V, CUSTOM */
const char *ifaceName(int i);

/* the "0 V" note choices: C0 .. C5 */
constexpr int NROOT = 6;
inline int rootNote(int i) { return 12 + 12 * i; }
} // namespace volt
