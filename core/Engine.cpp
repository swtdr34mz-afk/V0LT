/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
#include "Engine.h"
#include <algorithm>
#include <cmath>

namespace volt
{
namespace
{
constexpr double TWO_PI = 6.283185307179586;
bool voiceMode(int m) { return m == M_PITCH || m == M_GATE || m == M_TRIG || m == M_VELO || m == M_ENV; }
float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
} // namespace

void Engine::prepare(double sampleRate)
{
    sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    reset();
}

void Engine::reset()
{
    for (auto &c : ch)
        c = Chan();
    for (auto &j : jk)
        j = Jack();
    for (int j = 0; j < NJ; ++j) {
        jk[j].rnd = 0x9e3779b9u * (uint32_t)(j + 1);
        volts[j] = 0.0f;
    }
    counter = 0;
    wasPlaying = false;
    freePpq = internalPpq = 0.0;
    internalWas = false;
    midiPlaying = false;
    midiPpq = 0.0;
    midiTicks = 0;
    midiTickAge = 1e12;
    source = CS_STOPPED;
}

void Engine::allNotesOff()
{
    for (auto &c : ch) {
        c.nHeld = 0;
        for (auto &v : c.v)
            v.gate = false;
        std::fill(std::begin(c.noteHeld), std::end(c.noteHeld), false);
    }
    for (auto &j : jk) {
        j.gate = false;
        j.nq = 0;
        j.envGate = false;
        if (j.envStage == 1 || j.envStage == 2)
            j.envStage = 3;
    }
}

bool Engine::listens(int j, int c, const Settings &s) const { return s.j[j].channel == c && voiceMode(s.j[j].mode); }

float Engine::toDigital(int j, float v, const Settings &s) const
{
    const CalTable *c = cal[j];
    if (c != nullptr && c->valid && std::fabs(c->slope) > 1e-12f)
        return v / c->slope;
    return v / std::max(0.1f, s.fsVolts);
}

float Engine::pitchDigital(int j, double semis, const Settings &s) const
{
    const CalTable *c = cal[j];
    if (c != nullptr && c->valid && !s.j[j].down)
        return c->digitalFor((float)((semis - 69.0) / 12.0));
    return toDigital(j, (float)((semis - s.root) / 12.0), s);
}

void Engine::push(Jack &J, uint64_t when, bool on, uint32_t id)
{
    if (J.nq >= 16)
        return;
    /* (kept in time order) */
    int i = J.nq++;
    while (i > 0 && J.q[i - 1].when > when) {
        J.q[i] = J.q[i - 1];
        --i;
    }
    J.q[i] = {when, on, id};
}

/* a jack's source went on or off (a voice, or its note): what that means for its mode */
void Engine::gateEvent(int j, bool on, bool legatoChange, float vel, const Settings &s)
{
    const JackSettings &js = s.j[j];
    Jack &J = jk[j];
    const uint64_t d = (uint64_t)(delayMs(js.k[1]) * 0.001 * sr);
    switch (js.mode) {
    case M_GATE: {
        const float L = lengthMs(js.k[2]);
        const uint64_t len = (uint64_t)(L * 0.001 * sr);
        if (on) {
            ++activity[j];
            const bool newNote = !legatoChange || L > 0.0f;
            if (legatoChange && js.down) {
                /* RETRIG: the gate drops for 2 ms, so an envelope starts again */
                push(J, counter + d, false, 0);
                uint32_t id = ++J.lastOnId;
                push(J, counter + d + (uint64_t)(0.002 * sr), true, id);
                if (len > 0)
                    push(J, counter + d + (uint64_t)(0.002 * sr) + len, false, id);
            } else if (newNote) {
                uint32_t id = ++J.lastOnId;
                push(J, counter + d, true, id);
                if (len > 0)
                    push(J, counter + d + len, false, id);
            }
        } else if (L <= 0.0f) {
            push(J, counter + d, false, 0);
        }
        break;
    }
    case M_TRIG:
        if (on && (!js.down || vel >= 100.0f / 127.0f) && J.nTrig < 8) {
            J.trigAt[J.nTrig++] = counter + d;
            ++activity[j];
        }
        break;
    case M_ENV:
        if (on && !legatoChange) {
            J.envGate = true;
            J.envStage = 1;
            ++activity[j];
        } else if (!on) {
            J.envGate = false;
            if (J.envStage != 0)
                J.envStage = 3;
        }
        break;
    case M_PITCH:
    case M_VELO:
        if (on)
            ++activity[j];
        J.gate = on || (legatoChange && J.gate);
        break;
    default: break;
    }
}

void Engine::voiceOn(int c, int vi, int note, float vel, bool legato, const Settings &s)
{
    Voice &v = ch[c].v[vi];
    v.note = note;
    v.vel = vel;
    v.gate = true;
    v.age = counter;
    if (legato)
        ++v.legato;
    else
        ++v.ons;
    for (int j = 0; j < NJ; ++j)
        if (listens(j, c, s) && s.j[j].sel == vi)
            gateEvent(j, true, legato, vel, s);
}

void Engine::voiceOff(int c, int vi, const Settings &s)
{
    Voice &v = ch[c].v[vi];
    if (!v.gate)
        return;
    v.gate = false;
    for (int j = 0; j < NJ; ++j)
        if (listens(j, c, s) && s.j[j].sel == vi)
            gateEvent(j, false, false, v.vel, s);
}

void Engine::noteOn(int c, int note, float vel, const Settings &s)
{
    Chan &C = ch[c];
    /* the held notes (last note priority in mono) */
    int k = 0;
    for (int i = 0; i < C.nHeld; ++i)
        if (C.held[i] != note) {
            C.held[k] = C.held[i];
            C.heldVel[k++] = C.heldVel[i];
        }
    C.nHeld = k;
    if (C.nHeld < 32) {
        C.held[C.nHeld] = note;
        C.heldVel[C.nHeld++] = vel;
    }
    C.noteHeld[note] = true;
    C.noteVel[note] = vel;
    ++C.noteOns[note];
    /* the jacks that wait for this note only (drum triggers) */
    for (int j = 0; j < NJ; ++j)
        if (listens(j, c, s) && s.j[j].sel == NV + note)
            gateEvent(j, true, false, vel, s);

    if (C.nv <= 1) {
        voiceOn(c, 0, note, vel, C.v[0].gate, s);
        return;
    }
    /* poly: the voice already on this note, else the one free longest, else the oldest playing */
    int pick = -1;
    for (int i = 0; i < C.nv; ++i)
        if (C.v[i].gate && C.v[i].note == note)
            pick = i;
    if (pick >= 0) {
        voiceOn(c, pick, note, vel, true, s);
        return;
    }
    uint64_t best = UINT64_MAX;
    for (int i = 0; i < C.nv; ++i)
        if (!C.v[i].gate && C.v[i].age < best) {
            best = C.v[i].age;
            pick = i;
        }
    if (pick >= 0) {
        voiceOn(c, pick, note, vel, false, s);
        return;
    }
    best = UINT64_MAX;
    for (int i = 0; i < C.nv; ++i)
        if (C.v[i].age < best) {
            best = C.v[i].age;
            pick = i;
        }
    voiceOn(c, pick < 0 ? 0 : pick, note, vel, true, s);
}

void Engine::noteOff(int c, int note, const Settings &s)
{
    Chan &C = ch[c];
    if (!C.noteHeld[note])
        return;
    C.noteHeld[note] = false;
    int k = 0;
    for (int i = 0; i < C.nHeld; ++i)
        if (C.held[i] != note) {
            C.held[k] = C.held[i];
            C.heldVel[k++] = C.heldVel[i];
        }
    C.nHeld = k;
    for (int j = 0; j < NJ; ++j)
        if (listens(j, c, s) && s.j[j].sel == NV + note)
            gateEvent(j, false, false, 0.0f, s);

    if (C.nv <= 1) {
        if (C.v[0].gate && C.v[0].note == note) {
            if (C.nHeld > 0)
                voiceOn(c, 0, C.held[C.nHeld - 1], C.heldVel[C.nHeld - 1], true, s);
            else
                voiceOff(c, 0, s);
        }
        return;
    }
    for (int i = 0; i < C.nv; ++i)
        if (C.v[i].gate && C.v[i].note == note)
            voiceOff(c, i, s);
}

void Engine::handle(const Event &e, const Settings &s, bool &jumped)
{
    const uint8_t st = e.b[0];
    if (st >= 0xf8 || st == 0xf2) {
        if (st == 0xf8) {
            if (midiTickAge < sr * 0.5) {
                const double iv = midiTickAge;
                midiInterval = midiInterval <= 0.0 ? iv : midiInterval * 0.85 + iv * 0.15;
                midiBpm = std::max(20.0, std::min(400.0, 60.0 * sr / (midiInterval * 24.0)));
            }
            midiTickAge = 0.0;
            if (midiPlaying) {
                ++midiTicks;
                midiPpq = (double)midiTicks / 24.0;
            }
        } else if (st == 0xfa) {
            midiPlaying = true;
            midiTicks = -1;
            midiPpq = -1e-6;
        } else if (st == 0xfb) {
            midiPlaying = true;
        } else if (st == 0xfc) {
            midiPlaying = false;
        } else if (st == 0xf2 && e.len >= 3) {
            int spp = e.b[1] | (e.b[2] << 7);
            midiTicks = (long long)spp * 6 - 1;
            midiPpq = spp / 4.0 - 1e-6;
            jumped = true;
        }
        return;
    }
    const int type = st & 0xf0, c = (st & 0x0f) + 1;
    if (type == 0x90 && e.b[2] > 0) {
        noteOn(c, e.b[1] & 127, e.b[2] / 127.0f, s);
        noteOn(0, e.b[1] & 127, e.b[2] / 127.0f, s);
    } else if (type == 0x80 || (type == 0x90 && e.b[2] == 0)) {
        noteOff(c, e.b[1] & 127, s);
        noteOff(0, e.b[1] & 127, s);
    } else if (type == 0xb0) {
        const int n = e.b[1] & 127;
        if (n == 123 || n == 120) {
            for (int note = 0; note < 128; ++note) {
                noteOff(c, note, s);
                noteOff(0, note, s);
            }
        }
        ch[c].cc[n] = ch[0].cc[n] = e.b[2] / 127.0f;
    } else if (type == 0xe0) {
        int v = (e.b[1] | (e.b[2] << 7)) - 8192;
        ch[c].bend = ch[0].bend = clampf((float)v / 8191.0f, -1.0f, 1.0f);
    } else if (type == 0xd0) {
        ch[c].pressure = ch[0].pressure = e.b[1] / 127.0f;
    }
}

float Engine::sampleJack(int j, const Settings &s, bool playing, double ppq, double bpm, bool startEdge, bool jumpEdge)
{
    const JackSettings &js = s.j[j];
    Jack &J = jk[j];
    if (J.mode != js.mode) {
        uint32_t keep = J.rnd;
        J = Jack();
        J.rnd = keep;
        J.mode = js.mode;
    }
    const int c = js.channel < 0 || js.channel > 16 ? 1 : js.channel;
    const Chan &C = ch[c];
    const Voice &V = C.v[js.sel < NV ? js.sel : 0];
    auto rand01 = [&J]() {
        J.rnd ^= J.rnd << 13;
        J.rnd ^= J.rnd >> 17;
        J.rnd ^= J.rnd << 5;
        return (double)(J.rnd & 0xffffff) / 16777216.0;
    };
    auto slewTo = [&](double target, float ms) {
        if (!J.slewSet || ms < 0.5f) {
            J.slew = target;
            J.slewSet = true;
        } else {
            double a = 1.0 - std::exp(-1.0 / (ms * 0.001 * sr / 3.0));
            J.slew += (target - J.slew) * a;
        }
        return J.slew;
    };
    const double perQ = bpm / 60.0 / sr;   /* quarters per sample */
    switch (js.mode) {
    case M_PITCH: {
        double target = (V.note >= 0 ? V.note : s.root) + transposeSemis(js.k[1]) + fineCents(js.k[2]) / 100.0 + C.bend * s.bendRange;
        float g = glideMs(js.k[0]);
        if (!J.semisSet || g < 0.5f) {
            J.semis = target;
            J.semisSet = true;
        } else {
            double a = 1.0 - std::exp(-1.0 / (g * 0.001 * sr / 3.0));
            J.semis += (target - J.semis) * a;
        }
        return pitchDigital(j, J.semis, s);
    }
    case M_GATE: {
        while (J.nq > 0 && J.q[0].when <= counter) {
            const GateEv e = J.q[0];
            for (int i = 1; i < J.nq; ++i)
                J.q[i - 1] = J.q[i];
            --J.nq;
            if (e.on)
                J.gate = true;
            else if (e.id == 0 || e.id == J.lastOnId)
                J.gate = false;
        }
        return J.gate ? toDigital(j, gateLevel(js.k[0]), s) : 0.0f;
    }
    case M_TRIG: {
        for (int i = 0; i < J.nTrig;)
            if (J.trigAt[i] <= counter) {
                J.trigUntil = counter + (uint64_t)std::max(1.0, widthMs(js.k[2]) * 0.001 * sr);
                J.trigAt[i] = J.trigAt[--J.nTrig];
            } else
                ++i;
        return counter < J.trigUntil ? toDigital(j, gateLevel(js.k[0]), s) : 0.0f;
    }
    case M_VELO: {
        float c2 = curveOf(js.k[1]);
        double v = std::pow((double)V.vel, std::pow(3.0, (double)c2));
        double target = v * rangeV(js.k[0]);
        if (js.down && !V.gate)
            target = 0.0;
        return toDigital(j, (float)slewTo(target, slewMs(js.k[2])), s);
    }
    case M_MOD: {
        const int src = stepOf(js.k[1], NSOURCE);
        const float r = rangeV(js.k[0]);
        double v;
        if (src == 128)
            v = js.down ? C.bend * r : (C.bend + 1.0) * 0.5 * r;
        else {
            double u = src == 129 ? C.pressure : C.cc[src];
            v = js.down ? (2.0 * u - 1.0) * r : u * r;
        }
        return toDigital(j, (float)slewTo(v, slewMs(js.k[2])), s);
    }
    case M_CLOCK: {
        if (!playing) {
            J.clockIdx = -(1LL << 62);
            J.clockHighUntil = 0;
            return 0.0f;
        }
        const double per = divPerQuarter(stepOf(js.k[1], NDIV));
        const double ps = ppq - shiftMs(js.k[2]) * 0.001 * bpm / 60.0;
        if (ps < 0.0)
            return 0.0f;
        const double ph = ps * per + 1e-9;
        const long long idx = (long long)std::floor(ph);
        if (idx != J.clockIdx) {
            J.clockIdx = idx;
            ++activity[j];
            const double period = 1.0 / (per * perQ);   /* samples */
            J.clockHighUntil = counter + (uint64_t)std::max(1.0, std::min(0.005 * sr, period * 0.5));
        }
        bool high = js.down ? counter < J.clockHighUntil : (ph - std::floor(ph)) < 0.5;
        return high ? toDigital(j, gateLevel(js.k[0]), s) : 0.0f;
    }
    case M_RESET: {
        const int kind = stepOf(js.k[1], NRESET);
        const float lvl = toDigital(j, gateLevel(js.k[0]), s);
        const float sh = shiftMs(js.k[2]);
        if (kind == 1)
            return playing ? lvl : 0.0f;
        if (kind == 0) {
            if (startEdge || (jumpEdge && js.down)) {
                J.resetAt = counter + (uint64_t)(std::max(0.0f, sh) * 0.001f * sr);
                J.resetPending = true;
            }
            if (J.resetPending && counter >= J.resetAt) {
                J.resetPending = false;
                J.clockHighUntil = counter + (uint64_t)(0.005 * sr);
                ++activity[j];
            }
            return counter < J.clockHighUntil ? lvl : 0.0f;
        }
        /* BAR, 4 BARS: a pulse at each one's start */
        if (!playing) {
            J.clockIdx = -(1LL << 62);
            return 0.0f;
        }
        const double len = (kind == 2 ? 1.0 : 4.0) * std::max(1, s.beatsPerBar);
        const double ps = ppq - sh * 0.001 * bpm / 60.0;
        if (ps < 0.0)
            return 0.0f;
        const long long idx = (long long)std::floor(ps / len + 1e-9);
        if (idx != J.clockIdx) {
            J.clockIdx = idx;
            J.clockHighUntil = counter + (uint64_t)(0.005 * sr);
            ++activity[j];
        }
        return counter < J.clockHighUntil ? lvl : 0.0f;
    }
    case M_LFO: {
        const double q = lfoQuarters(stepOf(js.k[0], NLFORATE));
        const double ph = freePpq / q;
        const long long cyc = (long long)std::floor(ph);
        const double fr = ph - (double)cyc;
        if (cyc != J.lfoCycle) {
            if (J.lfoCycle == -1)
                J.lfoNext = rand01();
            J.lfoCycle = cyc;
            J.lfoRnd = rand01();
            J.lfoPrev = J.lfoNext;
            J.lfoNext = rand01();
            ++activity[j];
        }
        double u;
        switch (stepOf(js.k[1], NSHAPE)) {
        case 0: u = 0.5 + 0.5 * std::sin(TWO_PI * fr); break;
        case 1: u = fr < 0.5 ? 2.0 * fr : 2.0 - 2.0 * fr; break;
        case 2: u = fr; break;
        case 3: u = 1.0 - fr; break;
        case 4: u = fr < 0.5 ? 1.0 : 0.0; break;
        case 5: u = J.lfoRnd; break;
        default: u = J.lfoPrev + (J.lfoNext - J.lfoPrev) * (0.5 - 0.5 * std::cos(TWO_PI * 0.5 * fr)); break;
        }
        const double dv = depthV(js.k[2]);
        return toDigital(j, (float)(js.down ? (2.0 * u - 1.0) * dv : u * dv), s);
    }
    case M_ENV: {
        const double atk = envTimeMs(js.k[0]) * 0.001 * sr, dec = envTimeMs(js.k[1]) * 0.001 * sr;
        const double sus = js.k[2];
        switch (J.envStage) {
        case 1:
            J.env += 1.0 / std::max(1.0, atk);
            if (J.env >= 1.0) {
                J.env = 1.0;
                J.envStage = 2;
            }
            break;
        case 2: J.env += (sus - J.env) * (1.0 - std::exp(-3.0 / std::max(1.0, dec))); break;
        case 3:
            J.env -= J.env * (1.0 - std::exp(-3.0 / std::max(1.0, dec)));
            if (J.env < 1e-5) {
                J.env = 0.0;
                J.envStage = 0;
            }
            break;
        default: break;
        }
        return toDigital(j, (float)(J.env * (js.down ? 5.0 : 8.0)), s);
    }
    default: return 0.0f;
    }
}

void Engine::process(float *const *outs, int nOuts, int n, const Settings &s, const Transport &t, const Event *ev, int nev)
{
    /* how many voices each channel needs: the highest one a jack asks for */
    for (auto &c : ch)
        c.nv = 1;
    for (int j = 0; j < NJ; ++j)
        if (voiceMode(s.j[j].mode) && s.j[j].sel < NV && s.j[j].channel >= 0 && s.j[j].channel <= 16)
            ch[s.j[j].channel].nv = std::max(ch[s.j[j].channel].nv, s.j[j].sel + 1);

    const bool host = t.valid && t.playing;
    const double hostInc = t.bpm / 60.0 / sr;
    bool hostJump = false;
    if (host && wasPlaying && source == CS_HOST && std::fabs(t.ppq - expectPpq) > 0.02)
        hostJump = true;
    if (s.internalRun && !internalWas)
        internalPpq = 0.0;
    internalWas = s.internalRun;

    int e = 0;
    for (int i = 0; i < n; ++i) {
        bool jumped = hostJump && i == 0;
        while (e < nev && ev[e].pos <= i)
            handle(ev[e++], s, jumped);
        /* the clock: the host, else MIDI clock, else our own */
        bool playing = false;
        double ppq = 0.0, bpm = s.tempo;
        if (host) {
            playing = true;
            ppq = t.ppq + i * hostInc;
            bpm = t.bpm;
            source = CS_HOST;
        } else if (midiPlaying) {
            bpm = midiBpm;
            midiPpq = std::min(midiPpq + midiBpm / 60.0 / sr, (double)(midiTicks + 1) / 24.0 - 1e-7);
            playing = midiTicks >= 0;
            ppq = midiPpq;
            source = CS_MIDI;
        } else if (s.internalRun) {
            playing = true;
            ppq = internalPpq;
            internalPpq += s.tempo / 60.0 / sr;
            source = CS_INTERNAL;
        } else {
            source = CS_STOPPED;
            if (t.valid && t.bpm > 0.0)
                bpm = t.bpm;
            else if (midiClockSeen())
                bpm = midiBpm;
        }
        const bool startEdge = playing && !wasPlaying;
        wasPlaying = playing;
        if (playing)
            freePpq = ppq;
        else
            freePpq += bpm / 60.0 / sr;
        ppqNow = ppq;
        bpmNow = bpm;

        for (int j = 0; j < NJ; ++j) {
            float d = sampleJack(j, s, playing, ppq, bpm, startEdge, jumped && playing);
            if (j == calJack)
                d = calDigital;
            if (!s.armed || (s.j[j].mute && j != calJack))
                d = 0.0f;
            d = clampf(d, -1.0f, 1.0f);
            if (j < nOuts && outs[j] != nullptr)
                outs[j][i] = d;
            if (i == n - 1) {
                const CalTable *c = cal[j];
                volts[j] = c != nullptr && c->valid ? d * c->slope : d * s.fsVolts;
            }
        }
        ++counter;
        midiTickAge += 1.0;
    }
    while (e < nev) {
        bool jumped = false;
        handle(ev[e++], s, jumped);
    }
    if (host)
        expectPpq = t.ppq + n * hostInc;
    if (n <= 0)
        for (int j = 0; j < NJ; ++j)
            volts[j] = 0.0f;
}
} // namespace volt
