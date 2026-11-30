/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
/* V0LT's engine: MIDI in, eight control voltages out, sample by sample. No JUCE here (the tests use it as it is).
 *
 * Each jack listens to one MIDI channel (or all of them) and, there, to one of four voices - or, for gates and
 * triggers, to one note only (a drum module's trigger). It puts out what its mode says (Volt.h), in volts, turned into
 * the digital value the interface makes those volts from: through the jack's calibration when it has one (Cal.h),
 * else through the interface's full scale.
 *
 * The clock: the host's transport when it plays; else MIDI clock coming in (BR41NROD, a drum machine); else V0LT's own
 * (RUN, at TEMPO). Clocks, resets and LFOs lock to it. */
#pragma once
#include "Cal.h"
#include "Volt.h"
#include <cstdint>

namespace volt
{
struct JackSettings {
    int mode = M_OFF;
    int channel = 1;          /* 0: all channels, 1..16 */
    int sel = 0;              /* 0..3 the voice; 4 + n: note n only */
    float k[3] = {0, 0, 0};   /* the knobs A, B, C (0..1) */
    bool down = false;        /* the switch */
    bool mute = false;
};

struct Settings {
    JackSettings j[NJ];
    float fsVolts = 10.0f;    /* volts at digital 1.0, where a jack has no calibration of its own */
    int root = 48;            /* the note at 0 V (1 V/OCT) */
    int bendRange = 2;
    bool armed = false;       /* off: every jack at 0 V */
    bool internalRun = false; /* V0LT's own clock */
    double tempo = 120.0;
    int beatsPerBar = 4;
};

/* the host's transport at the block's start */
struct Transport {
    bool valid = false, playing = false;
    double ppq = 0.0, bpm = 120.0;
    int beatsPerBar = 4;
};

struct Event {
    int pos = 0;
    uint8_t b[3] = {0, 0, 0};
    int len = 0;
};

enum ClockSource { CS_STOPPED, CS_HOST, CS_MIDI, CS_INTERNAL };

class Engine
{
public:
    void prepare(double sampleRate);
    void reset();
    /* outs: up to NJ channels of n samples. A jack the calibration drives (calJack) puts out calDigital. */
    void process(float *const *outs, int nOuts, int n, const Settings &s, const Transport &t, const Event *ev, int nev);
    /* each jack's calibration (or none): pointers the owner keeps alive; changed only between blocks */
    const CalTable *cal[NJ] = {};
    int calJack = -1;
    float calDigital = 0.0f;
    void allNotesOff();

    /* what the panel shows */
    float volts[NJ] = {};               /* each jack, now (what the interface puts out, as V0LT figures it) */
    uint32_t activity[NJ] = {};         /* counts up with every note or pulse on the jack */
    ClockSource source = CS_STOPPED;
    double ppqNow = 0.0, bpmNow = 120.0;
    bool midiClockSeen() const { return midiTickAge < sr * 0.6; }

    /* volts -> digital for jack j (its calibration, else the full scale) */
    float toDigital(int j, float v, const Settings &s) const;
    /* the digital value of a pitch on jack j: semitones (60 = C4) */
    float pitchDigital(int j, double semis, const Settings &s) const;

private:
    double sr = 48000.0;
    struct Voice {
        int note = -1;
        float vel = 0.0f;
        bool gate = false;
        uint32_t ons = 0, legato = 0;
        uint64_t age = 0;
    };
    struct Chan {
        Voice v[NV];
        int nv = 1;                      /* voices the jacks ask for on this channel */
        int held[32];
        float heldVel[32];
        int nHeld = 0;
        bool noteHeld[128] = {};
        float noteVel[128] = {};
        uint32_t noteOns[128] = {};
        float cc[128] = {};
        float bend = 0.0f, pressure = 0.0f;
    };
    Chan ch[17];
    uint64_t counter = 0;

    struct GateEv {
        uint64_t when;
        bool on;
        uint32_t id;
    };
    struct Jack {
        int mode = -1;
        uint32_t seenOn = 0, seenLegato = 0;
        double semis = 60.0;
        bool semisSet = false;
        GateEv q[16];
        int nq = 0;
        bool gate = false;
        uint32_t lastOnId = 0;
        uint64_t trigUntil = 0;
        uint64_t trigAt[8];
        int nTrig = 0;
        double slew = 0.0;
        bool slewSet = false;
        double env = 0.0;
        int envStage = 0;   /* 0 idle 1 attack 2 decay/sustain 3 release */
        bool envGate = false;
        double lfoRnd = 0.0, lfoPrev = 0.0, lfoNext = 0.0;
        long long lfoCycle = -1;
        long long clockIdx = -(1LL << 62);
        uint64_t clockHighUntil = 0;
        uint64_t resetAt = 0;
        bool resetPending = false;
        uint32_t rnd = 12345u;
    };
    Jack jk[NJ];

    /* the transport, per sample */
    bool wasPlaying = false;
    double expectPpq = 0.0;
    double freePpq = 0.0;               /* runs always: the LFOs' phase while nothing plays */
    double internalPpq = 0.0;
    bool internalWas = false;
    /* MIDI clock in */
    bool midiPlaying = false;
    double midiPpq = 0.0, midiBpm = 120.0;
    long long midiTicks = 0;
    double midiTickAge = 1e12, midiInterval = 0.0;

    void handle(const Event &e, const Settings &s, bool &jumped);
    void noteOn(int c, int note, float vel, const Settings &s);
    void noteOff(int c, int note, const Settings &s);
    void voiceOn(int c, int vi, int note, float vel, bool legato, const Settings &s);
    void voiceOff(int c, int vi, const Settings &s);
    void gateEvent(int j, bool on, bool legatoChange, float vel, const Settings &s);
    void push(Jack &J, uint64_t when, bool on, uint32_t id);
    float sampleJack(int j, const Settings &s, bool playing, double ppq, double bpm, bool startEdge, bool jumpEdge);
    bool listens(int j, int c, const Settings &s) const;
};
} // namespace volt
