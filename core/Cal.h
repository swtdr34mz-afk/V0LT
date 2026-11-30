/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
/* The calibration: V0LT puts a few voltages out of one jack into a VCO's 1 V/oct input, listens to the VCO on an input
 * of the interface, and measures its pitch at each. From that it knows two things:
 *  - how many volts the interface really makes per digital unit (its full scale), and
 *  - how the VCO really tracks: the table of digital value -> pitch, which TUNED pitch plays through, so every note
 *    lands in tune - even where the VCO's 1 V/oct is a little off.
 * No JUCE here; the plugin runs the steps (CalRun in the processor), the tests run them against a simulated VCO. */
#pragma once
#include <cmath>
#include <string>
#include <vector>

namespace volt
{
/* a pitch, measured: its frequency in Hz (0: none found), and how clear it was (0..1) */
struct Pitch {
    double hz = 0.0;
    double clarity = 0.0;
    double rms = 0.0;
};
/* the pitch of a periodic signal (a VCO's saw, square, triangle or sine) - to a fraction of a cent: a YIN search for
 * the period, then the period measured over as many cycles as the buffer holds */
Pitch detectPitch(const float *x, int n, double sampleRate, double fmin = 14.0, double fmax = 9000.0);

constexpr int MAXCAL = 24;

struct CalTable {
    bool valid = false;
    int n = 0;
    float d[MAXCAL] = {};      /* digital value */
    float oct[MAXCAL] = {};    /* octaves from A4 = 440 Hz: log2(f / 440) */
    float errCents[MAXCAL] = {};
    float slope = 0.0f;        /* octaves per digital unit (the line through all points) */
    float icpt = 0.0f;         /* the line's octave at digital 0 */
    float maxErr = 0.0f;       /* the VCO's worst tracking error, cents, against the line */
    int input = 0;             /* the input it was heard on */
    std::string when;          /* (shown) */

    float unitsPerVolt() const { return std::fabs(slope) > 1e-12f ? 1.0f / slope : 0.0f; }
    float fullScale() const { return std::fabs(slope); }
    /* the digital value that plays this pitch (octaves from A4): through the measured points, outside them along
     * the line */
    float digitalFor(float o) const;
    /* the pitch a digital value plays */
    float octFor(float dv) const;
    std::string toText() const;
    static CalTable fromText(const std::string &);
};

/* the steps of one calibration, without the audio: it says what to put out, is told what was heard, and decides */
class CalPlan
{
public:
    enum State { WAITING, MEASURE, DONE, FAILED };
    void start();
    State state() const { return st; }
    /* what to put out now (MEASURE), and how long to wait before listening, in seconds */
    float output() const { return out; }
    double settle() const { return settleS; }
    /* the pitch heard at output() */
    void heard(const Pitch &p);
    const CalTable &result() const { return table; }
    const std::string &message() const { return msg; }
    int done() const { return (int)pts.size(); }
    int total() const { return planned; }
    /* (for the panel's picture while it runs) */
    struct Point {
        float d, hz;
    };
    std::vector<Point> points() const { return pts; }

private:
    void fail(const std::string &m);
    void finish();
    void next();
    State st = WAITING;
    float out = 0.0f;
    double settleS = 0.3;
    int phase = 0;
    float f0 = 0.0f, upv = 0.0f;
    std::vector<float> plan;
    size_t planIdx = 0;
    int planned = 0;
    std::vector<Point> pts;
    float holdHz = 0.0f;
    CalTable table;
    std::string msg;
};
} // namespace volt
