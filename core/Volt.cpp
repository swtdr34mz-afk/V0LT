/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
#include "Volt.h"
#include <cmath>
#include <cstdio>

namespace volt
{
namespace
{
std::string fmt(const char *f, double v)
{
    char b[48];
    std::snprintf(b, sizeof b, f, v);
    return b;
}
std::string ms(float v)
{
    if (v < 0.05f)
        return "0 ms";
    if (v < 10.0f)
        return fmt("%.1f ms", v);
    if (v < 1000.0f)
        return fmt("%.0f ms", v);
    return fmt("%.2f s", v / 1000.0f);
}
std::string volts(float v) { return fmt("%.1f V", v); }
} // namespace

const char *modeName(int m)
{
    static const char *N[NMODE] = {"OFF", "PITCH", "GATE", "TRIG", "VELO", "MOD", "CLOCK", "RESET", "LFO", "ENV"};
    return m >= 0 && m < NMODE ? N[m] : "?";
}
const char *modeLong(int m)
{
    static const char *N[NMODE] = {"0 V, nothing",
                                   "1 V per octave from the voice's note",
                                   "high while the note is held",
                                   "a short pulse on every note",
                                   "the note's velocity as a voltage",
                                   "a CC, pitch bend or pressure as a voltage",
                                   "clock pulses, locked to the transport",
                                   "reset, run or bar pulses",
                                   "an LFO locked to the tempo",
                                   "an envelope from the voice's gate"};
    return m >= 0 && m < NMODE ? N[m] : "";
}

const char *divName(int i)
{
    static const char *N[NDIV] = {"1 BAR", "1/2", "1/4", "1/8", "1/16", "1/32", "1/4 T", "1/8 T", "1/16 T", "1/8 .", "24 PPQN", "48 PPQN", "96 PPQN"};
    return i >= 0 && i < NDIV ? N[i] : "?";
}
double divPerQuarter(int i)
{
    static const double P[NDIV] = {0.25, 0.5, 1, 2, 4, 8, 1.5, 3, 6, 4.0 / 3.0, 24, 48, 96};
    return i >= 0 && i < NDIV ? P[i] : 1.0;
}
const char *resetName(int i)
{
    static const char *N[NRESET] = {"RESET", "RUN", "BAR", "4 BARS"};
    return i >= 0 && i < NRESET ? N[i] : "?";
}
const char *lfoRateName(int i)
{
    static const char *N[NLFORATE] = {"8 BARS", "4 BARS", "2 BARS", "1 BAR", "1/2", "1/4", "1/8", "1/16", "1/32", "1/2 T", "1/4 T", "1/8 T"};
    return i >= 0 && i < NLFORATE ? N[i] : "?";
}
double lfoQuarters(int i)
{
    static const double Q[NLFORATE] = {32, 16, 8, 4, 2, 1, 0.5, 0.25, 0.125, 4.0 / 3.0, 2.0 / 3.0, 1.0 / 3.0};
    return i >= 0 && i < NLFORATE ? Q[i] : 4.0;
}
const char *shapeName(int i)
{
    static const char *N[NSHAPE] = {"SINE", "TRIANGLE", "RAMP UP", "RAMP DOWN", "SQUARE", "S&H", "DRIFT"};
    return i >= 0 && i < NSHAPE ? N[i] : "?";
}
std::string sourceName(int i)
{
    if (i == 128)
        return "BEND";
    if (i == 129)
        return "PRESSURE";
    if (i == 1)
        return "CC 1 MOD";
    if (i == 7)
        return "CC 7 VOL";
    if (i == 64)
        return "CC 64 SUS";
    if (i == 74)
        return "CC 74 CUT";
    return "CC " + std::to_string(i);
}
std::string noteName(int n)
{
    static const char *N[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (n < 0 || n > 127)
        return "?";
    return std::string(N[n % 12]) + std::to_string(n / 12 - 1);
}
std::string selName(int i)
{
    if (i < NV)
        return "VOICE " + std::to_string(i + 1);
    return "NOTE " + noteName(i - NV);
}

int stepOf(float v, int steps)
{
    if (steps <= 1)
        return 0;
    int s = (int)std::lround(v * (float)(steps - 1));
    return s < 0 ? 0 : s >= steps ? steps - 1 : s;
}

float gateLevel(float a) { return 1.0f + 9.0f * a; }
float delayMs(float b) { return 50.0f * b * b; }
float lengthMs(float c) { return c < 0.02f ? 0.0f : 5.0f * std::pow(400.0f, (c - 0.02f) / 0.98f); }
float widthMs(float c) { return 1.0f + 49.0f * c * c; }
float rangeV(float a) { return 1.0f + 9.0f * a; }
float slewMs(float c) { return 2000.0f * c * c; }
float glideMs(float a) { return 2000.0f * a * a; }
float transposeSemis(float b) { return (float)(stepOf(b, 49) - 24); }
float fineCents(float c) { return (c - 0.5f) * 200.0f; }
float shiftMs(float c) { return (c - 0.5f) * 100.0f; }
float curveOf(float b) { return (b - 0.5f) * 2.0f; }
float envTimeMs(float v) { return std::pow(10000.0f, v); }
float depthV(float c) { return 10.0f * c; }

int knobSteps(int mode, int knob)
{
    if (mode == M_PITCH && knob == 1)
        return 49;
    if (mode == M_MOD && knob == 1)
        return NSOURCE;
    if (mode == M_CLOCK && knob == 1)
        return NDIV;
    if (mode == M_RESET && knob == 1)
        return NRESET;
    if (mode == M_LFO && knob == 0)
        return NLFORATE;
    if (mode == M_LFO && knob == 1)
        return NSHAPE;
    return 0;
}

float knobDefault(int mode, int knob)
{
    const float level5 = 4.0f / 9.0f;
    switch (mode) {
    case M_PITCH: return knob == 0 ? 0.0f : 0.5f;
    case M_GATE: return knob == 0 ? level5 : 0.0f;
    case M_TRIG: return knob == 0 ? level5 : knob == 1 ? 0.0f : 0.2857f;
    case M_VELO: return knob == 0 ? level5 : knob == 1 ? 0.5f : 0.0f;
    case M_MOD: return knob == 0 ? level5 : knob == 1 ? 1.0f / 129.0f : 0.1f;
    case M_CLOCK: return knob == 0 ? level5 : knob == 1 ? 4.0f / 12.0f : 0.5f;
    case M_RESET: return knob == 0 ? level5 : knob == 1 ? 0.0f : 0.5f;
    case M_LFO: return knob == 0 ? 3.0f / 11.0f : knob == 1 ? 0.0f : 0.5f;
    case M_ENV: return knob == 0 ? 0.175f : knob == 1 ? 0.62f : 0.6f;
    default: return 0.0f;
    }
}

const char *switchUp(int mode)
{
    switch (mode) {
    case M_PITCH: return "TUNED";
    case M_GATE: return "LEGATO";
    case M_TRIG: return "ALL NOTES";
    case M_VELO: return "HOLD";
    case M_MOD: case M_LFO: return "0 .. +V";
    case M_CLOCK: return "50 %";
    case M_RESET: return "START";
    case M_ENV: return "PEAK 8 V";
    default: return "";
    }
}
const char *switchDown(int mode)
{
    switch (mode) {
    case M_PITCH: return "1 V/OCT";
    case M_GATE: return "RETRIG";
    case M_TRIG: return "ACCENTS";
    case M_VELO: return "GATED";
    case M_MOD: case M_LFO: return "-V .. +V";
    case M_CLOCK: return "TRIG";
    case M_RESET: return "+ LOOPS";
    case M_ENV: return "PEAK 5 V";
    default: return "";
    }
}

KnobText knobText(int mode, int knob, float v)
{
    switch (mode) {
    case M_PITCH:
        if (knob == 0)
            return {"GLIDE", ms(glideMs(v))};
        if (knob == 1) {
            int s = (int)transposeSemis(v);
            return {"TRANSPOSE", s == 0 ? "0 st" : fmt(s > 0 ? "+%.0f st" : "%.0f st", s)};
        }
        return {"FINE", fmt(fineCents(v) >= 0.0f ? "+%.0f ct" : "%.0f ct", fineCents(v))};
    case M_GATE:
        if (knob == 0)
            return {"LEVEL", volts(gateLevel(v))};
        if (knob == 1)
            return {"DELAY", ms(delayMs(v))};
        return {"LENGTH", lengthMs(v) <= 0.0f ? "HELD" : ms(lengthMs(v))};
    case M_TRIG:
        if (knob == 0)
            return {"LEVEL", volts(gateLevel(v))};
        if (knob == 1)
            return {"DELAY", ms(delayMs(v))};
        return {"WIDTH", ms(widthMs(v))};
    case M_VELO:
        if (knob == 0)
            return {"RANGE", volts(rangeV(v))};
        if (knob == 1) {
            float c = curveOf(v);
            return {"CURVE", std::fabs(c) < 0.05f ? "LINEAR" : c < 0 ? fmt("SOFT %.0f", -c * 100.0f) : fmt("HARD %.0f", c * 100.0f)};
        }
        return {"SLEW", ms(slewMs(v))};
    case M_MOD:
        if (knob == 0)
            return {"RANGE", volts(rangeV(v))};
        if (knob == 1)
            return {"SOURCE", sourceName(stepOf(v, NSOURCE))};
        return {"SLEW", ms(slewMs(v))};
    case M_CLOCK:
        if (knob == 0)
            return {"LEVEL", volts(gateLevel(v))};
        if (knob == 1)
            return {"DIVISION", divName(stepOf(v, NDIV))};
        return {"SHIFT", fmt(shiftMs(v) >= 0.0f ? "+%.1f ms" : "%.1f ms", shiftMs(v))};
    case M_RESET:
        if (knob == 0)
            return {"LEVEL", volts(gateLevel(v))};
        if (knob == 1)
            return {"KIND", resetName(stepOf(v, NRESET))};
        return {"SHIFT", fmt(shiftMs(v) >= 0.0f ? "+%.1f ms" : "%.1f ms", shiftMs(v))};
    case M_LFO:
        if (knob == 0)
            return {"RATE", lfoRateName(stepOf(v, NLFORATE))};
        if (knob == 1)
            return {"SHAPE", shapeName(stepOf(v, NSHAPE))};
        return {"DEPTH", volts(depthV(v))};
    case M_ENV:
        if (knob == 0)
            return {"ATTACK", ms(envTimeMs(v))};
        if (knob == 1)
            return {"DECAY", ms(envTimeMs(v))};
        return {"SUSTAIN", fmt("%.0f %%", v * 100.0f)};
    default: return {"-", ""};
    }
}

const char *ifaceName(int i)
{
    static const char *N[NIFACE] = {"MEASURED", "+-10 V", "+-5 V", "CUSTOM"};
    return i >= 0 && i < NIFACE ? N[i] : "?";
}
} // namespace volt
