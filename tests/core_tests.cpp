/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
/* V0LT's engine tests, without JUCE:
 *  - the pitch detector: saw, square and sine from 20 Hz to 5 kHz at 44.1, 48 and 96 kHz, to a fraction of a cent
 *  - a whole calibration against a simulated interface and VCO (a full scale that is not 10 V, a VCO a little off
 *    1 V/oct and bowed at the top): it measures, and TUNED then plays every note in tune; an AC-coupled output, no
 *    signal and a jack in the wrong input are caught and told
 *  - gates (delay, fixed length, RETRIG), mono last-note priority, poly voices, drum triggers on one note only
 *  - CLOCK, RESET, BAR on the host's transport, on MIDI clock and on V0LT's own; host loops
 *  - LFO and envelope in their ranges; disarmed and muted jacks at 0 V; the same output at any block size */
#include "Engine.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace volt;
static int fails = 0, checks = 0;
#define CHECK(c, ...)                                                                                                       \
    do {                                                                                                                    \
        ++checks;                                                                                                           \
        if (!(c)) {                                                                                                         \
            ++fails;                                                                                                        \
            std::printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                                \
            std::printf(__VA_ARGS__);                                                                                       \
            std::printf("\n");                                                                                              \
        }                                                                                                                   \
    } while (0)

static uint32_t rs = 1234567u;
static float noise()
{
    rs ^= rs << 13;
    rs ^= rs >> 17;
    rs ^= rs << 5;
    return (float)(rs & 0xffff) / 65536.0f - 0.5f;
}

static std::vector<float> wave(int shape, double hz, double sr, int n, float amp = 0.5f, float nz = 0.002f)
{
    std::vector<float> x((size_t)n);
    double ph = 0.37;
    for (int i = 0; i < n; ++i) {
        double v = shape == 0 ? 2.0 * ph - 1.0 : shape == 1 ? (ph < 0.5 ? 1.0 : -1.0) : std::sin(6.283185307 * ph);
        x[(size_t)i] = (float)(amp * v) + nz * noise();
        ph += hz / sr;
        ph -= std::floor(ph);
    }
    return x;
}

static void testPitch()
{
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (double hz : {20.6, 32.7, 55.0, 110.0, 261.63, 440.0, 1046.5, 2093.0, 4186.0})
            for (int shape = 0; shape < 3; ++shape) {
                auto x = wave(shape, hz, sr, (int)(sr * 0.35));
                Pitch p = detectPitch(x.data(), (int)x.size(), sr);
                double cents = p.hz > 0 ? 1200.0 * std::log2(p.hz / hz) : 9999.0;
                CHECK(std::fabs(cents) < 0.5, "pitch %.2f Hz shape %d at %.0f: %.3f Hz (%.3f cents)", hz, shape, sr, p.hz, cents);
            }
    std::vector<float> quiet(20000, 0.0f);
    CHECK(detectPitch(quiet.data(), 20000, 48000.0).hz == 0.0, "silence gives no pitch");
    std::vector<float> nz(20000);
    for (auto &v : nz)
        v = noise() * 0.6f;
    CHECK(detectPitch(nz.data(), 20000, 48000.0).hz == 0.0, "noise gives no pitch");
}

/* the simulated rig: an interface with fs volts at full scale, a VCO tracking vpo octaves per volt, bowed */
struct Rig {
    double fs = 7.3, vpo = 1.02, bow = 0.004, f0 = 130.81;
    bool ac = false;         /* an AC-coupled output: the held voltage sinks */
    bool wrongInput = false; /* the jack in an FM input: the pitch barely moves */
    bool silent = false;
    double hz(float d, double heldS = 0.0) const
    {
        double v = d * fs;
        if (ac)
            v *= std::exp(-heldS / 0.5);
        if (wrongInput)
            v *= 0.01;
        return f0 * std::pow(2.0, v * vpo + bow * v * v);
    }
};

static CalPlan runCal(const Rig &rig, double sr = 48000.0)
{
    CalPlan plan;
    plan.start();
    int guard = 0;
    while (plan.state() == CalPlan::MEASURE && ++guard < 60) {
        double f = rig.hz(plan.output(), plan.settle());
        auto x = wave(0, f, sr, (int)(sr * 0.35), rig.silent ? 0.0f : 0.4f, rig.silent ? 0.0f : 0.003f);
        plan.heard(detectPitch(x.data(), (int)x.size(), sr));
    }
    return plan;
}

static void testCalibration()
{
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        Rig rig;
        CalPlan p = runCal(rig, sr);
        CHECK(p.state() == CalPlan::DONE, "calibration done at %.0f (%s)", sr, p.message().c_str());
        if (p.state() != CalPlan::DONE)
            continue;
        const CalTable &t = p.result();
        CHECK(t.n >= 6, "enough points: %d", t.n);
        /* the interface's scale as V0LT sees it: volts per unit, for a 1 V/oct VCO */
        double expectFs = rig.fs * rig.vpo;
        CHECK(std::fabs(t.fullScale() - expectFs) / expectFs < 0.05, "full scale %.3f, expected about %.3f", t.fullScale(), expectFs);
        /* TUNED: every note inside the measured span in tune (A4 = 440) */
        double worst = 0.0;
        for (int note = 24; note <= 100; ++note) {
            float o = (float)((note - 69) / 12.0);
            if (o < t.oct[0] || o > t.oct[t.n - 1])
                continue;
            double f = rig.hz(t.digitalFor(o));
            double want = 440.0 * std::pow(2.0, (note - 69) / 12.0);
            worst = std::max(worst, std::fabs(1200.0 * std::log2(f / want)));
        }
        CHECK(worst < 6.0, "TUNED notes within %.2f cents (a bowed VCO, between the points)", worst);
        /* and at the measured points themselves, exact */
        for (int i = 0; i < t.n; ++i) {
            double f = rig.hz(t.digitalFor(t.oct[i]));
            CHECK(std::fabs(1200.0 * std::log2(f / (440.0 * std::pow(2.0, t.oct[i])))) < 0.6, "point %d in tune", i);
        }
        CalTable back = CalTable::fromText(t.toText());
        CHECK(back.valid && back.n == t.n && std::fabs(back.slope - t.slope) < 1e-6f, "the table saved and read back");
        CHECK(std::fabs(t.octFor(t.digitalFor(0.3f)) - 0.3f) < 1e-4f, "octFor undoes digitalFor");
    }
    {
        Rig rig;
        rig.vpo = -1.0;   /* an inverting output */
        CalPlan p = runCal(rig);
        CHECK(p.state() == CalPlan::DONE, "an inverting interface calibrates (%s)", p.message().c_str());
        if (p.state() == CalPlan::DONE) {
            double f = rig.hz(p.result().digitalFor(0.0f));
            CHECK(std::fabs(1200.0 * std::log2(f / 440.0)) < 1.0, "inverted: A4 in tune (%.2f Hz)", f);
        }
    }
    {
        Rig rig;
        rig.ac = true;
        CalPlan p = runCal(rig);
        CHECK(p.state() == CalPlan::FAILED, "an AC-coupled output is caught");
    }
    {
        Rig rig;
        rig.silent = true;
        CalPlan p = runCal(rig);
        CHECK(p.state() == CalPlan::FAILED && p.message().find("Nothing heard") != std::string::npos, "no signal: told (%s)", p.message().c_str());
    }
    {
        Rig rig;
        rig.wrongInput = true;
        CalPlan p = runCal(rig);
        CHECK(p.state() == CalPlan::FAILED && p.message().find("does not follow") != std::string::npos, "wrong input: told (%s)", p.message().c_str());
    }
}

/* ---------------------------------------------------------------------------------------- engine --- */
struct Run {
    Engine e;
    Settings s;
    Transport t;
    double sr = 48000.0;
    std::vector<std::vector<float>> out;
    std::vector<Event> pending;
    Run()
    {
        s.armed = true;
        s.fsVolts = 10.0f;
        e.prepare(sr);
    }
    void jack(int j, int mode, int channel = 1, int sel = 0)
    {
        s.j[j].mode = mode;
        s.j[j].channel = channel;
        s.j[j].sel = sel;
        for (int k = 0; k < 3; ++k)
            s.j[j].k[k] = knobDefault(mode, k);
    }
    void midi(long long at, uint8_t a, uint8_t b = 0, uint8_t c = 0)
    {
        Event ev;
        ev.pos = (int)at;
        ev.b[0] = a, ev.b[1] = b, ev.b[2] = c;
        ev.len = a >= 0xf8 ? 1 : 3;
        pending.push_back(ev);
    }
    /* n samples in blocks of bs; the events at their absolute sample */
    void render(int n, int bs = 256, const std::function<void(Transport &, long long)> &tr = nullptr)
    {
        out.assign(NJ, std::vector<float>((size_t)n, 0.0f));
        long long done = 0;
        while (done < n) {
            int m = (int)std::min<long long>(bs, n - done);
            std::vector<Event> ev;
            for (auto &p : pending)
                if (p.pos >= done && p.pos < done + m) {
                    Event q = p;
                    q.pos -= (int)done;
                    ev.push_back(q);
                }
            if (tr)
                tr(t, done);
            float *o[NJ];
            for (int j = 0; j < NJ; ++j)
                o[j] = out[(size_t)j].data() + done;
            e.process(o, NJ, m, s, t, ev.data(), (int)ev.size());
            done += m;
        }
    }
    int edges(int j, float thr = 0.1f) const
    {
        int c = 0;
        float prev = 0.0f;
        for (float v : out[(size_t)j]) {
            if (prev < thr && v >= thr)
                ++c;
            prev = v;
        }
        return c;
    }
    int firstHigh(int j, int from = 0, float thr = 0.1f) const
    {
        for (size_t i = (size_t)from; i < out[(size_t)j].size(); ++i)
            if (out[(size_t)j][i] >= thr)
                return (int)i;
        return -1;
    }
};

static void testGates()
{
    {
        Run r;
        r.jack(0, M_GATE);
        r.jack(1, M_PITCH);
        r.midi(1000, 0x90, 60, 100);
        r.midi(5000, 0x80, 60, 0);
        r.render(8000);
        CHECK(r.firstHigh(0) == 1000, "gate on at the note: %d", r.firstHigh(0));
        CHECK(std::fabs(r.out[0][3000] - 0.5f) < 1e-4f, "gate at 5 V on a 10 V interface: %f", r.out[0][3000]);
        CHECK(r.out[0][5001] == 0.0f, "gate off at the note off");
        CHECK(std::fabs(r.out[1][3000] - 1.0f / 10.0f) < 1e-5f, "C4 is +1 V when 0 V is C3: %f", r.out[1][3000]);
    }
    {
        Run r;
        r.jack(0, M_GATE);
        r.s.j[0].k[1] = std::sqrt(10.0f / 50.0f);   /* delay 10 ms */
        r.midi(1000, 0x90, 60, 100);
        r.render(4000);
        CHECK(std::abs(r.firstHigh(0) - (1000 + 480)) <= 1, "gate delayed 10 ms: %d", r.firstHigh(0));
    }
    {
        Run r;
        r.jack(0, M_GATE);
        r.s.j[0].k[2] = 0.02f + 0.98f * (float)(std::log(100.0 / 5.0) / std::log(400.0));   /* 100 ms */
        r.midi(1000, 0x90, 60, 100);
        r.midi(1100, 0x80, 60, 0);
        r.render(12000);
        int on = 0;
        for (float v : r.out[0])
            on += v > 0.1f;
        CHECK(std::abs(on - 4800) <= 2, "fixed length 100 ms whatever the note: %d", on);
    }
    {
        /* mono: last note priority, legato; RETRIG gives a gap */
        Run r;
        r.jack(0, M_PITCH);
        r.jack(1, M_GATE);
        r.jack(2, M_GATE);
        r.s.j[2].down = true;   /* RETRIG */
        r.midi(100, 0x90, 60, 100);
        r.midi(2000, 0x90, 64, 100);
        r.midi(4000, 0x80, 64, 0);
        r.midi(6000, 0x80, 60, 0);
        r.render(8000);
        CHECK(std::fabs(r.out[0][3000] - 16.0f / 120.0f) < 1e-5f, "the newer note plays");
        CHECK(std::fabs(r.out[0][5000] - 12.0f / 120.0f) < 1e-5f, "back to the held note");
        CHECK(r.edges(1) == 1, "LEGATO: one gate for the phrase (%d)", r.edges(1));
        CHECK(r.edges(2) == 3, "RETRIG: a new gate for each change (%d)", r.edges(2));
    }
    {
        /* poly: two voices on channel 2 */
        Run r;
        r.jack(0, M_PITCH, 2, 0);
        r.jack(1, M_PITCH, 2, 1);
        r.jack(2, M_GATE, 2, 0);
        r.jack(3, M_GATE, 2, 1);
        r.midi(100, 0x91, 60, 100);
        r.midi(200, 0x91, 67, 100);
        r.midi(300, 0x90, 72, 100);   /* channel 1: nobody listens */
        r.render(2000);
        CHECK(std::fabs(r.out[0][1000] - 12.0f / 120.0f) < 1e-5f && std::fabs(r.out[1][1000] - 19.0f / 120.0f) < 1e-5f, "two voices, two pitches");
        CHECK(r.out[2][1000] > 0.1f && r.out[3][1000] > 0.1f, "two gates");
    }
    {
        /* drum triggers: one note each, 5 ms */
        Run r;
        r.jack(0, M_TRIG, 10, NV + 36);
        r.jack(1, M_TRIG, 10, NV + 38);
        r.jack(2, M_TRIG, 0, NV + 36);   /* all channels */
        r.midi(100, 0x99, 36, 100);
        r.midi(3000, 0x99, 38, 60);
        r.midi(6000, 0x99, 36, 127);
        r.render(9000);
        CHECK(r.edges(0) == 2 && r.edges(1) == 1 && r.edges(2) == 2, "triggers by note: %d %d %d", r.edges(0), r.edges(1), r.edges(2));
        int w = 0;
        for (int i = 100; i < 1000; ++i)
            w += r.out[0][(size_t)i] > 0.1f;
        CHECK(std::abs(w - 240) <= 2, "trigger 5 ms: %d", w);
    }
    {
        /* ACCENTS: only the loud ones */
        Run r;
        r.jack(0, M_TRIG, 1, 0);
        r.s.j[0].down = true;
        r.midi(100, 0x90, 60, 80);
        r.midi(200, 0x80, 60, 0);
        r.midi(2000, 0x90, 60, 110);
        r.render(4000);
        CHECK(r.edges(0) == 1, "accents only: %d", r.edges(0));
    }
}

static void testClocks()
{
    {
        Run r;
        r.jack(0, M_CLOCK);                         /* 1/16 */
        r.jack(1, M_CLOCK);
        r.s.j[1].k[1] = 10.0f / 12.0f;              /* 24 PPQN */
        r.jack(2, M_RESET);                         /* a pulse on start */
        r.jack(3, M_RESET);
        r.s.j[3].k[1] = 1.0f / 3.0f;                /* RUN */
        r.jack(4, M_RESET);
        r.s.j[4].k[1] = 2.0f / 3.0f;                /* BAR */
        r.t.valid = true;
        r.t.bpm = 120.0;
        const int n = 96000;   /* 2 s = 4 beats */
        r.render(n, 256, [&](Transport &t, long long at) {
            t.playing = at >= 4864;
            t.ppq = t.playing ? (at - 4864) / 48000.0 * 2.0 : 0.0;
        });
        CHECK(r.edges(0) == 15 || r.edges(0) == 16, "1/16 for 1.9 s at 120: %d", r.edges(0));
        CHECK(r.firstHigh(0) == 4864, "the first pulse on the start: %d", r.firstHigh(0));
        CHECK(std::abs(r.edges(1) - 91) <= 1, "24 PPQN: %d", r.edges(1));
        CHECK(r.edges(2) == 1 && r.firstHigh(2) == 4864, "one reset, on the start");
        CHECK(r.firstHigh(3) == 4864 && r.out[3][n - 1] > 0.1f, "RUN high while playing");
        CHECK(r.edges(4) == 1, "BAR: one bar started: %d", r.edges(4));
    }
    {
        /* a loop: the reset fires again with + LOOPS */
        Run r;
        r.jack(0, M_RESET);
        r.s.j[0].down = true;
        r.jack(1, M_RESET);
        r.t.valid = true;
        r.t.playing = true;
        r.t.bpm = 120.0;
        r.render(48000, 512, [&](Transport &t, long long at) {
            long long a = at % 24064;   /* (a loop of 47 blocks) */
            t.ppq = a / 48000.0 * 2.0;
        });
        CHECK(r.edges(0) == 2, "+ LOOPS: a reset at the start and the loop: %d", r.edges(0));
        CHECK(r.edges(1) == 1, "START: only the start: %d", r.edges(1));
    }
    {
        /* MIDI clock in: 120 BPM, 1/4 */
        Run r;
        r.jack(0, M_CLOCK);
        r.s.j[0].k[1] = 2.0f / 12.0f;
        r.midi(1000, 0xfa);
        double tick = 48000.0 * 60.0 / 120.0 / 24.0;
        for (int i = 0; i < 24 * 4; ++i)
            r.midi(1000 + (long long)std::lround(i * tick), 0xf8);
        r.render(48000 * 2 + 2000);
        CHECK(r.edges(0) == 4, "MIDI clock: four quarters: %d", r.edges(0));
        CHECK(r.firstHigh(0) == 1000 && r.firstHigh(0, 14000) == 25000, "on the ticks: %d", r.firstHigh(0));
        CHECK(std::fabs(r.e.bpmNow - 120.0) < 0.5, "MIDI tempo %.2f", r.e.bpmNow);
    }
    {
        /* our own clock */
        Run r;
        r.jack(0, M_CLOCK);
        r.s.j[0].k[1] = 2.0f / 12.0f;
        r.s.internalRun = true;
        r.s.tempo = 90.0;
        r.render(48000 * 2);
        CHECK(r.edges(0) == 3, "RUN at 90: three quarters in 2 s: %d", r.edges(0));
    }
    {
        /* SHIFT: 10 ms later */
        Run r;
        r.jack(0, M_CLOCK);
        r.s.j[0].k[2] = 0.6f;
        r.s.internalRun = true;
        r.render(4000);
        CHECK(std::abs(r.firstHigh(0) - 480) <= 1, "shifted 10 ms: %d", r.firstHigh(0));
    }
}

static void testModulation()
{
    Run r;
    r.jack(0, M_LFO);
    r.jack(1, M_LFO);
    r.s.j[1].down = true;   /* bipolar */
    r.jack(2, M_ENV);
    r.jack(3, M_MOD);       /* CC 1 */
    r.jack(4, M_VELO);
    r.s.internalRun = true;
    r.midi(100, 0x90, 60, 127);
    r.midi(200, 0xb0, 1, 127);
    r.midi(60000, 0x80, 60, 0);
    r.render(96000);
    float lo0 = 9, hi0 = -9, lo1 = 9, hi1 = -9, envMax = 0;
    for (size_t i = 0; i < 96000; ++i) {
        lo0 = std::min(lo0, r.out[0][i]), hi0 = std::max(hi0, r.out[0][i]);
        lo1 = std::min(lo1, r.out[1][i]), hi1 = std::max(hi1, r.out[1][i]);
        envMax = std::max(envMax, r.out[2][i]);
    }
    CHECK(lo0 > -1e-4f && hi0 > 0.49f && hi0 < 0.5001f, "LFO 0..5 V: %f %f", lo0, hi0);
    CHECK(lo1 < -0.49f && hi1 > 0.49f, "LFO -5..+5 V: %f %f", lo1, hi1);
    CHECK(envMax > 0.79f && envMax < 0.8001f, "envelope peaks at 8 V: %f", envMax);
    CHECK(r.out[2][95999] < 0.01f, "envelope released");
    CHECK(std::fabs(r.out[3][40000] - 0.5f) < 0.01f, "CC 1 at 127: 5 V: %f", r.out[3][40000]);
    CHECK(std::fabs(r.out[4][40000] - 0.5f) < 0.01f, "velocity 127: 5 V: %f", r.out[4][40000]);
}

static void testSafety()
{
    Run r;
    for (int j = 0; j < NJ; ++j)
        r.jack(j, M_GATE);
    r.s.armed = false;
    r.midi(10, 0x90, 60, 100);
    r.render(2000);
    float mx = 0;
    for (auto &o : r.out)
        for (float v : o)
            mx = std::max(mx, std::fabs(v));
    CHECK(mx == 0.0f, "not armed: every jack at 0 V");
    Run m;
    m.jack(0, M_GATE);
    m.s.j[0].mute = true;
    m.midi(10, 0x90, 60, 100);
    m.render(2000);
    CHECK(m.edges(0) == 0, "muted: 0 V");
    /* a calibration's value goes out on its jack, even muted */
    Run c;
    c.jack(0, M_PITCH);
    c.s.j[0].mute = true;
    c.e.calJack = 0;
    c.e.calDigital = 0.25f;
    c.render(100);
    CHECK(c.out[0][50] == 0.25f, "the calibration drives its jack");
    /* a calibrated jack: volts through its own scale */
    Run k;
    CalTable t;
    t.valid = true;
    t.n = 2;
    t.d[0] = 0.0f, t.d[1] = 0.2f;
    t.oct[0] = -1.0f, t.oct[1] = 0.0f;
    t.slope = 5.0f;   /* 5 V per unit */
    t.icpt = -1.0f;
    k.e.cal[0] = &t;
    k.jack(0, M_GATE);
    k.midi(10, 0x90, 60, 100);
    k.render(200);
    CHECK(std::fabs(k.out[0][100] - 1.0f) < 1e-5f, "5 V on a 5 V-per-unit jack is 1.0: %f", k.out[0][100]);
    k.e.cal[1] = &t;
    k.jack(1, M_PITCH);
    k.midi(10, 0x90, 69, 100);
    k.render(200);
    CHECK(std::fabs(k.out[1][100] - 0.2f) < 1e-5f, "TUNED: A4 where the table has 440 Hz: %f", k.out[1][100]);
}

static void testBlockSizes()
{
    std::vector<std::vector<float>> ref;
    for (int bs : {512, 64, 37, 1024}) {
        Run r;
        r.jack(0, M_GATE);
        r.jack(1, M_PITCH);
        r.s.j[1].k[0] = 0.2f;   /* glide */
        r.jack(2, M_CLOCK);
        r.jack(3, M_LFO);
        r.jack(4, M_ENV);
        r.jack(5, M_TRIG);
        r.jack(6, M_VELO);
        r.s.j[6].k[2] = 0.3f;
        r.jack(7, M_RESET);
        r.s.internalRun = true;
        r.midi(300, 0x90, 48, 90);
        r.midi(9000, 0x90, 55, 40);
        r.midi(15000, 0x80, 55, 0);
        r.midi(20000, 0x80, 48, 0);
        r.render(30000, bs);
        if (ref.empty())
            ref = r.out;
        else {
            float d = 0;
            for (int j = 0; j < NJ; ++j)
                for (size_t i = 0; i < ref[(size_t)j].size(); ++i)
                    d = std::max(d, std::fabs(ref[(size_t)j][i] - r.out[(size_t)j][i]));
            CHECK(d < 1e-6f, "block size %d: the same output (%g)", bs, d);
        }
    }
}

static void testTexts()
{
    for (int m = 0; m < NMODE; ++m)
        for (int k = 0; k < 3; ++k)
            for (float v : {0.0f, 0.37f, 1.0f}) {
                auto t = knobText(m, k, v);
                CHECK(t.name.size() <= 10 && t.value.size() <= 11, "label fits: %s %s", t.name.c_str(), t.value.c_str());
            }
    CHECK(selName(NV + 36) == "NOTE C2", "note names: %s", selName(NV + 36).c_str());
}

int main()
{
    testPitch();
    testCalibration();
    testGates();
    testClocks();
    testModulation();
    testSafety();
    testBlockSizes();
    testTexts();
    std::printf("%d checks, %d failed\n", checks, fails);
    std::printf("%s\n", fails ? "TESTS FAILED" : "ALL TESTS PASSED");
    return fails ? 1 : 0;
}
