/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
#include "PluginProcessor.h"
#include "SwtdGesture.h"

using namespace volt;

namespace
{
const char *WHAT[8] = {"mode", "ch", "sel", "a", "b", "c", "sw", "mute"};
enum { W_MODE, W_CH, W_SEL, W_A, W_B, W_C, W_SW, W_MUTE };

struct Factory {
    const char *name;
    void (*make)(std::function<void(int j, int mode, int ch, int sel, std::array<float, 3> k, bool sw)> set);
};
float divK(int i) { return (float)i / (float)(NDIV - 1); }
float ccK(int cc) { return (float)cc / (float)(NSOURCE - 1); }
float rateK(int i) { return (float)i / (float)(NLFORATE - 1); }
float shapeK(int i) { return (float)i / (float)(NSHAPE - 1); }
float kindK(int i) { return (float)i / (float)(NRESET - 1); }
std::array<float, 3> defs(int mode) { return {knobDefault(mode, 0), knobDefault(mode, 1), knobDefault(mode, 2)}; }
std::array<float, 3> with(int mode, int k, float v)
{
    auto a = defs(mode);
    a[(size_t)k] = v;
    return a;
}

const Factory FACTORY[] = {
    {"MONO VOICE", [](auto set) {
         set(0, M_PITCH, 1, 0, defs(M_PITCH), false);
         set(1, M_GATE, 1, 0, defs(M_GATE), false);
         set(2, M_VELO, 1, 0, defs(M_VELO), false);
         set(3, M_MOD, 1, 0, defs(M_MOD), false);
         set(4, M_ENV, 1, 0, defs(M_ENV), false);
         set(5, M_CLOCK, 1, 0, defs(M_CLOCK), false);
         set(6, M_RESET, 1, 0, defs(M_RESET), false);
         set(7, M_LFO, 1, 0, defs(M_LFO), false);
     }},
    {"TWO VOICES", [](auto set) {
         set(0, M_PITCH, 1, 0, defs(M_PITCH), false);
         set(1, M_GATE, 1, 0, defs(M_GATE), false);
         set(2, M_PITCH, 2, 0, defs(M_PITCH), false);
         set(3, M_GATE, 2, 0, defs(M_GATE), false);
         set(4, M_MOD, 1, 0, with(M_MOD, 1, ccK(74)), false);
         set(5, M_CLOCK, 1, 0, defs(M_CLOCK), false);
         set(6, M_RESET, 1, 0, defs(M_RESET), false);
         set(7, M_LFO, 1, 0, {rateK(2), shapeK(1), 0.5f}, true);
     }},
    {"POLY 4", [](auto set) {
         for (int v = 0; v < 4; ++v) {
             set(v, M_PITCH, 1, v, defs(M_PITCH), false);
             set(4 + v, M_GATE, 1, v, defs(M_GATE), false);
         }
     }},
    {"T0X1C 4 TRACKS", [](auto set) {
         for (int t = 0; t < 4; ++t) {
             set(2 * t, M_PITCH, t + 1, 0, defs(M_PITCH), false);
             set(2 * t + 1, M_GATE, t + 1, 0, defs(M_GATE), false);
         }
     }},
    {"DRUM TRIGGERS", [](auto set) {
         const int notes[8] = {36, 38, 42, 46, 39, 37, 45, 49};
         for (int i = 0; i < 8; ++i)
             set(i, M_TRIG, 10, NV + notes[i], defs(M_TRIG), false);
     }},
    {"CLOCK HUB", [](auto set) {
         set(0, M_CLOCK, 1, 0, with(M_CLOCK, 1, divK(2)), false);
         set(1, M_CLOCK, 1, 0, with(M_CLOCK, 1, divK(3)), false);
         set(2, M_CLOCK, 1, 0, with(M_CLOCK, 1, divK(4)), true);
         set(3, M_CLOCK, 1, 0, with(M_CLOCK, 1, divK(10)), true);
         set(4, M_CLOCK, 1, 0, with(M_CLOCK, 1, divK(7)), false);
         set(5, M_RESET, 1, 0, with(M_RESET, 1, kindK(0)), false);
         set(6, M_RESET, 1, 0, with(M_RESET, 1, kindK(1)), false);
         set(7, M_RESET, 1, 0, with(M_RESET, 1, kindK(2)), false);
     }},
    {"MODULATION", [](auto set) {
         set(0, M_LFO, 1, 0, {rateK(5), shapeK(0), 0.5f}, false);
         set(1, M_LFO, 1, 0, {rateK(3), shapeK(1), 0.5f}, true);
         set(2, M_LFO, 1, 0, {rateK(1), shapeK(6), 0.4f}, false);
         set(3, M_LFO, 1, 0, {rateK(7), shapeK(5), 0.5f}, true);
         set(4, M_MOD, 1, 0, with(M_MOD, 1, ccK(74)), false);
         set(5, M_MOD, 1, 0, with(M_MOD, 1, ccK(71)), false);
         set(6, M_MOD, 1, 0, with(M_MOD, 1, ccK(128)), true);
         set(7, M_MOD, 1, 0, with(M_MOD, 1, ccK(129)), false);
     }},
    {"KEYBOARD SPLIT", [](auto set) {
         set(0, M_PITCH, 1, 0, defs(M_PITCH), false);
         set(1, M_GATE, 1, 0, defs(M_GATE), false);
         set(2, M_VELO, 1, 0, defs(M_VELO), false);
         set(3, M_PITCH, 2, 0, with(M_PITCH, 0, 0.12f), false);
         set(4, M_GATE, 2, 0, defs(M_GATE), true);
         set(5, M_MOD, 2, 0, defs(M_MOD), false);
         set(6, M_CLOCK, 1, 0, with(M_CLOCK, 1, divK(10)), true);
         set(7, M_RESET, 1, 0, with(M_RESET, 1, kindK(1)), false);
     }},
};
constexpr int NFACTORY = (int)(sizeof(FACTORY) / sizeof(FACTORY[0]));
} // namespace

/* ======================================================================================= layout === */
juce::AudioProcessorValueTreeState::ParameterLayout V0ltProcessor::createLayout(std::shared_ptr<std::array<std::atomic<int>, NJ>> modes)
{
    juce::AudioProcessorValueTreeState::ParameterLayout L;
    for (int j = 0; j < NJ; ++j) {
        const juce::String n = "Out " + juce::String(j + 1) + " ";
        auto grp = std::make_unique<juce::AudioProcessorParameterGroup>("out" + juce::String(j + 1), "OUT " + juce::String(j + 1), " | ");
        juce::StringArray modeNames;
        for (int m = 0; m < NMODE; ++m)
            modeNames.add(modeName(m));
        grp->addChild(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID(jid(j, "mode"), 1), n + "Mode", modeNames, M_OFF));
        grp->addChild(std::make_unique<juce::AudioParameterInt>(juce::ParameterID(jid(j, "ch"), 1), n + "Channel", 0, 16, 1,
                                                                juce::AudioParameterIntAttributes().withStringFromValueFunction([](int v, int) {
                                                                    return v == 0 ? juce::String("ALL") : juce::String(v);
                                                                })));
        grp->addChild(std::make_unique<juce::AudioParameterInt>(juce::ParameterID(jid(j, "sel"), 1), n + "Voice", 0, NSEL - 1, 0,
                                                                juce::AudioParameterIntAttributes().withStringFromValueFunction([](int v, int) {
                                                                    return juce::String(selName(v));
                                                                })));
        for (int k = 0; k < 3; ++k) {
            const char *w = k == 0 ? "a" : k == 1 ? "b" : "c";
            auto text = [modes, j, k](float v, int) {
                int m = (*modes)[(size_t)j].load();
                auto t = knobText(m, k, v);
                return juce::String(t.value);
            };
            grp->addChild(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID(jid(j, w), 1), n + juce::String::charToString((juce::juce_wchar)('A' + k)),
                                                                      juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f,
                                                                      juce::AudioParameterFloatAttributes().withStringFromValueFunction(text)));
        }
        grp->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(jid(j, "sw"), 1), n + "Switch", false,
                                                                 juce::AudioParameterBoolAttributes().withStringFromValueFunction([modes, j](bool v, int) {
                                                                     int m = (*modes)[(size_t)j].load();
                                                                     return juce::String(v ? switchDown(m) : switchUp(m));
                                                                 })));
        grp->addChild(std::make_unique<juce::AudioParameterBool>(juce::ParameterID(jid(j, "mute"), 1), n + "Mute", false));
        L.add(std::move(grp));
    }
    L.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("arm", 1), "Arm (outputs live)", false));
    juce::StringArray ifaces;
    for (int i = 0; i < NIFACE; ++i)
        ifaces.add(juce::String(ifaceName(i)).replace("+-", juce::String::fromUTF8("\xc2\xb1")));
    L.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID("iface", 1), "Interface scale", ifaces, 0));
    L.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID("fs", 1), "Custom full scale", juce::NormalisableRange<float>(1.0f, 20.0f, 0.01f),
                                                      10.0f, juce::AudioParameterFloatAttributes().withLabel("V").withStringFromValueFunction([](float v, int) {
                                                          return juce::String(v, 2) + " V";
                                                      })));
    juce::StringArray roots;
    for (int i = 0; i < NROOT; ++i)
        roots.add(juce::String(noteName(rootNote(i))));
    L.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID("root", 1), "0 V note", roots, 3));
    L.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID("bend", 1), "Bend range", 0, 24, 2));
    L.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID("run", 1), "Run (own clock)", false));
    L.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID("tempo", 1), "Tempo", juce::NormalisableRange<float>(30.0f, 300.0f, 0.1f), 120.0f,
                                                      juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
                                                          return juce::String(v, 1) + " BPM";
                                                      })));
    return L;
}

V0ltProcessor::V0ltProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("CAL IN", juce::AudioChannelSet::stereo(), true)
                         .withOutput("OUT 1-2", juce::AudioChannelSet::stereo(), true)
                         .withOutput("OUT 3-4", juce::AudioChannelSet::stereo(), true)
                         .withOutput("OUT 5-6", juce::AudioChannelSet::stereo(), true)
                         .withOutput("OUT 7-8", juce::AudioChannelSet::stereo(), true)),
      juce::Thread("V0LT calibration"),
      modeCache(std::make_shared<std::array<std::atomic<int>, NJ>>()),
      apvts(*this, nullptr, "V0LT", createLayout(modeCache))
{
    for (int j = 0; j < NJ; ++j)
        for (int w = 0; w < 8; ++w)
            jparams[(size_t)j][(size_t)w] = apvts.getParameter(jid(j, WHAT[w]));
    pArm = apvts.getParameter("arm");
    pIface = apvts.getParameter("iface");
    pFs = apvts.getParameter("fs");
    pRoot = apvts.getParameter("root");
    pBend = apvts.getParameter("bend");
    pRun = apvts.getParameter("run");
    pTempo = apvts.getParameter("tempo");
    for (auto &p : pendingNew)
        p.store(false);
    factorySetup(0);
    for (int j = 0; j < NJ; ++j)
        (*modeCache)[(size_t)j].store(modeOf(j));
    loadUserSetups();
    loadCalibrations();
    collector.reset(48000.0);
    virtualCb.collector = &collector;
    startThread(juce::Thread::Priority::low);
}

V0ltProcessor::~V0ltProcessor()
{
    if (virtualIn != nullptr)
        virtualIn->stop();
    virtualIn.reset();
    signalThreadShouldExit();
    heardEvent.signal();
    stopThread(2000);
}

juce::RangedAudioParameter *V0ltProcessor::jp(int j, const char *what) const
{
    for (int w = 0; w < 8; ++w)
        if (std::strcmp(WHAT[w], what) == 0)
            return jparams[(size_t)j][(size_t)w];
    return nullptr;
}
int V0ltProcessor::modeOf(int j) const
{
    auto *p = jparams[(size_t)j][W_MODE];
    return juce::jlimit(0, NMODE - 1, (int)std::lround(p->convertFrom0to1(p->getValue())));
}
float V0ltProcessor::knobOf(int j, int k) const { return jparams[(size_t)j][(size_t)(W_A + k)]->getValue(); }

void V0ltProcessor::setParam(juce::RangedAudioParameter *p, float plain)
{
    if (p == nullptr)
        return;
    swtd::gestureBegin(p);
    p->setValueNotifyingHost(p->convertTo0to1(plain));
    swtd::gestureEnd(p);
}

void V0ltProcessor::chooseMode(int j, int mode)
{
    setParam(jparams[(size_t)j][W_MODE], (float)mode);
    (*modeCache)[(size_t)j].store(mode);
    for (int k = 0; k < 3; ++k)
        setParam(jparams[(size_t)j][(size_t)(W_A + k)], knobDefault(mode, k));
    setParam(jparams[(size_t)j][W_SW], 0.0f);
    /* (a note of its own only for gates and triggers) */
    int sel = (int)std::lround(jparams[(size_t)j][W_SEL]->convertFrom0to1(jparams[(size_t)j][W_SEL]->getValue()));
    if (sel >= NV && mode != M_GATE && mode != M_TRIG)
        setParam(jparams[(size_t)j][W_SEL], 0.0f);
}

volt::Settings V0ltProcessor::currentSettings(bool audioThread) const
{
    Settings s;
    for (int j = 0; j < NJ; ++j) {
        auto &P = jparams[(size_t)j];
        auto plain = [&](int w) { return P[(size_t)w]->convertFrom0to1(P[(size_t)w]->getValue()); };
        s.j[j].mode = juce::jlimit(0, NMODE - 1, (int)std::lround(plain(W_MODE)));
        s.j[j].channel = juce::jlimit(0, 16, (int)std::lround(plain(W_CH)));
        s.j[j].sel = juce::jlimit(0, NSEL - 1, (int)std::lround(plain(W_SEL)));
        for (int k = 0; k < 3; ++k)
            s.j[j].k[k] = P[(size_t)(W_A + k)]->getValue();
        s.j[j].down = P[W_SW]->getValue() > 0.5f;
        s.j[j].mute = P[W_MUTE]->getValue() > 0.5f;
    }
    s.armed = pArm->getValue() > 0.5f;
    s.fsVolts = scaleVolts(audioThread);
    s.root = rootNote(juce::jlimit(0, NROOT - 1, (int)std::lround(pRoot->convertFrom0to1(pRoot->getValue()))));
    s.bendRange = (int)std::lround(pBend->convertFrom0to1(pBend->getValue()));
    s.internalRun = pRun->getValue() > 0.5f;
    s.tempo = pTempo->convertFrom0to1(pTempo->getValue());
    return s;
}

float V0ltProcessor::scaleVolts(bool audioThread) const
{
    int i = juce::jlimit(0, NIFACE - 1, (int)std::lround(pIface->convertFrom0to1(pIface->getValue())));
    if (i == 1)
        return 10.0f;
    if (i == 2)
        return 5.0f;
    if (i == 3)
        return pFs->convertFrom0to1(pFs->getValue());
    /* MEASURED: what the calibrated jacks found (the same interface), else 10 V */
    float sum = 0.0f;
    int n = 0;
    auto count = [&] {
        for (auto &t : live)
            if (t.valid) {
                sum += t.fullScale();
                ++n;
            }
    };
    if (audioThread)
        count();   /* (the audio thread owns the live tables: no lock) */
    else {
        const juce::SpinLock::ScopedLockType l(calLock);
        count();
    }
    return n > 0 ? sum / (float)n : 10.0f;
}

bool V0ltProcessor::scaleMeasured() const
{
    const juce::SpinLock::ScopedLockType l(calLock);
    for (auto &t : live)
        if (t.valid)
            return true;
    return false;
}

/* ========================================================================================= audio === */
bool V0ltProcessor::isBusesLayoutSupported(const BusesLayout &l) const
{
    if (l.outputBuses.isEmpty() || l.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;
    for (int b = 1; b < l.outputBuses.size(); ++b)
        if (!l.outputBuses[b].isDisabled() && l.outputBuses[b] != juce::AudioChannelSet::stereo())
            return false;
    for (auto &in : l.inputBuses)
        if (!in.isDisabled() && in != juce::AudioChannelSet::stereo() && in != juce::AudioChannelSet::mono())
            return false;
    return true;
}

void V0ltProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    engine.prepare(sr);
    outBuf.assign(NJ, std::vector<float>((size_t)juce::jmax(64, samplesPerBlock), 0.0f));
    events.clear();
    events.reserve(2048);
    capLen = (int)(sr * 0.35);
    capBuf.assign((size_t)capLen, 0.0f);
    capPos = 0;
    collector.reset(sr);
#if (JUCE_MAC || JUCE_LINUX) && !(defined(JUCE_ALSA) && JUCE_ALSA == 0)
    if (isStandalone() && virtualIn == nullptr) {
        /* our own MIDI input, seen by other apps as a MIDI output named "V0LT" */
        virtualIn = juce::MidiInput::createNewDevice("V0LT", &virtualCb);
        if (virtualIn != nullptr)
            virtualIn->start();
    }
#endif
    {
        const juce::SpinLock::ScopedLockType l(calLock);
        for (int j = 0; j < NJ; ++j) {
            live[(size_t)j] = pending[(size_t)j];
            engine.cal[j] = live[(size_t)j].valid ? &live[(size_t)j] : nullptr;
            pendingNew[(size_t)j].store(false);
        }
    }
}

void V0ltProcessor::processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midi)
{
    juce::ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    /* the calibrations the message thread has made new */
    for (int j = 0; j < NJ; ++j)
        if (pendingNew[(size_t)j].load(std::memory_order_acquire)) {
            const juce::SpinLock::ScopedTryLockType tl(calLock);
            if (tl.isLocked()) {
                live[(size_t)j] = pending[(size_t)j];
                engine.cal[j] = live[(size_t)j].valid ? &live[(size_t)j] : nullptr;
                pendingNew[(size_t)j].store(false);
            }
        }
    Settings s = currentSettings(true);
    for (int j = 0; j < NJ; ++j)
        (*modeCache)[(size_t)j].store(s.j[j].mode, std::memory_order_relaxed);

    /* CAL IN: the chosen channel (read before the outputs are written - they share the buffer) */
    const float *in = nullptr;
    {
        auto *bus = getBus(true, 0);
        const int want = calInput.load();
        if (bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0) {
            int c = getChannelIndexInProcessBlockBuffer(true, 0, juce::jmin(want, bus->getNumberOfChannels() - 1));
            if (c >= 0 && c < buffer.getNumChannels())
                in = buffer.getReadPointer(c);
        }
        inputConnected.store(in != nullptr);
    }
    float peak = 0.0f;
    if (in != nullptr) {
        for (int i = 0; i < n; ++i)
            peak = juce::jmax(peak, std::fabs(in[i]));
        inLevel.store(juce::jmax(peak, inLevel.load() * 0.92f));
        /* a calibration listening */
        int ph = capPhase.load(std::memory_order_acquire);
        if (ph == 1) {
            int left = settleLeft.load() - n;
            settleLeft.store(left);
            if (left <= 0) {
                capPos = 0;
                capPhase.store(2, std::memory_order_release);
            }
        } else if (ph == 2) {
            int m = juce::jmin(n, capLen - capPos);
            std::copy(in, in + m, capBuf.begin() + capPos);
            capPos += m;
            if (capPos >= capLen) {
                capPhase.store(3, std::memory_order_release);
                heardEvent.signal();
            }
        }
    } else
        inLevel.store(inLevel.load() * 0.9f);

    /* MIDI: the host's, and the standalone's own input */
    if (isStandalone() && virtualIn != nullptr)
        collector.removeNextBlockOfMessages(midi, n);
    events.clear();
    for (const auto m : midi) {
        if (events.size() >= 2048)
            break;
        const auto msg = m.getMessage();
        if (msg.getRawDataSize() > 3 || msg.isSysEx())
            continue;
        Event e;
        e.pos = juce::jlimit(0, juce::jmax(0, n - 1), m.samplePosition);
        e.len = msg.getRawDataSize();
        for (int b = 0; b < e.len; ++b)
            e.b[b] = msg.getRawData()[b];
        events.push_back(e);
        if (!msg.isMidiClock())
            midiSeen.fetch_add(1);
    }

    /* the host's transport */
    Transport t;
    if (auto *ph = getPlayHead())
        if (auto pos = ph->getPosition()) {
            t.valid = true;
            t.playing = pos->getIsPlaying();
            t.ppq = pos->getPpqPosition().orFallback(0.0);
            t.bpm = pos->getBpm().orFallback(120.0);
            if (auto ts = pos->getTimeSignature())
                t.beatsPerBar = juce::jmax(1, ts->numerator * 4 / juce::jmax(1, ts->denominator));
            s.beatsPerBar = t.beatsPerBar;
            if (isStandalone())
                t.valid = false;   /* (the standalone's player has no transport: V0LT's own clock or MIDI clock) */
        }

    const int running = calJack.load();
    engine.calJack = running;
    engine.calDigital = calOut.load();

    /* the engine, in pieces as large as the buffers prepared */
    if (outBuf.empty()) {
        buffer.clear();   /* (never prepared: nothing to put out) */
        return;
    }
    const int chunk = (int)outBuf[0].size();
    int done = 0, e0 = 0;
    std::vector<Event> &ev = events;
    while (done < n) {
        const int m = juce::jmin(chunk, n - done);
        int e1 = e0;
        while (e1 < (int)ev.size() && ev[(size_t)e1].pos < done + m)
            ++e1;
        for (int e = e0; e < e1; ++e)
            ev[(size_t)e].pos -= done;
        float *o[NJ];
        for (int j = 0; j < NJ; ++j)
            o[j] = outBuf[(size_t)j].data();
        engine.process(o, NJ, m, s, t, ev.data() + e0, e1 - e0);
        e0 = e1;
        /* into the outputs: jack j on bus j / 2, channel j % 2 */
        if (done == 0)
            for (int c = 0; c < buffer.getNumChannels(); ++c)
                buffer.clear(c, 0, n);
        int outs = 0;
        for (int j = 0; j < NJ; ++j) {
            auto *bus = getBus(false, j / 2);
            if (bus == nullptr || !bus->isEnabled() || bus->getNumberOfChannels() <= j % 2)
                continue;
            int c = getChannelIndexInProcessBlockBuffer(false, j / 2, j % 2);
            if (c < 0 || c >= buffer.getNumChannels())
                continue;
            ++outs;
            buffer.copyFrom(c, done, outBuf[(size_t)j].data(), m);
        }
        outChannels.store(outs);
        done += m;
    }
    if (n == 0)
        buffer.clear();

    for (int j = 0; j < NJ; ++j) {
        volts[(size_t)j].store(engine.volts[j]);
        activity[(size_t)j].store(engine.activity[j]);
    }
    clockSource.store((int)engine.source);
    bpmNow.store(engine.bpmNow);
    ppqNow.store(engine.ppqNow);
    midiClockSeen.store(engine.midiClockSeen());
}

/* ================================================================================== calibration === */
juce::File V0ltProcessor::calFile()
{
    /* (the self test keeps its own) */
    auto test = juce::SystemStats::getEnvironmentVariable("V0LT_CAL_FILE", {});
    if (test.isNotEmpty())
        return juce::File(test);
    /* (the folder BR41NROD, SYNC0P and the other SWTD AUDIO tools share) */
    juce::PropertiesFile::Options o;
    o.applicationName = "V0LT";
    o.folderName = "SWTD AUDIO";
    o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    return o.getDefaultFile().getParentDirectory().getChildFile("V0LT Calibration.txt");
}

void V0ltProcessor::loadCalibrations()
{
    auto f = calFile();
    if (!f.existsAsFile())
        return;
    juce::StringArray lines;
    lines.addLines(f.loadFileAsString());
    for (auto &l : lines) {
        int j = l.upToFirstOccurrenceOf(" ", false, false).getIntValue() - 1;
        if (j < 0 || j >= NJ)
            continue;
        CalTable t = CalTable::fromText(l.fromFirstOccurrenceOf(" ", false, false).toStdString());
        if (t.valid) {
            tables[(size_t)j] = t;
            publish(j);
        }
    }
}

void V0ltProcessor::saveCalibrations()
{
    const juce::ScopedLock tl(tablesLock);
    juce::String s;
    for (int j = 0; j < NJ; ++j)
        if (tables[(size_t)j].valid)
            s << (j + 1) << " " << juce::String(tables[(size_t)j].toText()) << "\n";
    auto f = calFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText(s);
}

void V0ltProcessor::publish(int j)
{
    const juce::ScopedLock tl(tablesLock);
    const juce::SpinLock::ScopedLockType l(calLock);
    pending[(size_t)j] = tables[(size_t)j];
    pending[(size_t)j].when.clear();   /* (no string to copy on the audio thread) */
    pendingNew[(size_t)j].store(true, std::memory_order_release);
    /* (before the first block: straight in) */
    if (outBuf.empty()) {
        live[(size_t)j] = pending[(size_t)j];
        engine.cal[j] = live[(size_t)j].valid ? &live[(size_t)j] : nullptr;
        pendingNew[(size_t)j].store(false);
    }
}

volt::CalTable V0ltProcessor::calTable(int j) const
{
    const juce::ScopedLock l(tablesLock);
    return tables[(size_t)juce::jlimit(0, NJ - 1, j)];
}

bool V0ltProcessor::startCalibration(int j, juce::String &why)
{
    if (j < 0 || j >= NJ) {
        why = "Choose a jack.";
        return false;
    }
    if (pArm->getValue() < 0.5f) {
        why = "ARM the outputs first: the calibration puts voltages out of the jack.";
        return false;
    }
    if (!inputConnected.load()) {
        why = "V0LT gets no input. In your DAW, feed the VCO's audio into V0LT's side-chain input (CAL IN).";
        return false;
    }
    if (calSt.load() == CAL_RUNNING)
        stopCalibration();
    {
        const juce::ScopedLock l(planLock);
        plan.start();
        calMsg = plan.message();
    }
    calOut.store(plan.output());
    settleLeft.store((int)(plan.settle() * sr));
    calJack.store(j);
    calSt.store(CAL_RUNNING);
    calStartedMs.store(juce::Time::getMillisecondCounterHiRes());
    capPhase.store(1, std::memory_order_release);
    return true;
}

void V0ltProcessor::stopCalibration()
{
    capPhase.store(0);
    calJack.store(-1);
    calOut.store(0.0f);
    if (calSt.load() == CAL_RUNNING) {
        calSt.store(CAL_IDLE);
        const juce::ScopedLock l(planLock);
        calMsg = "Stopped.";
    }
}

void V0ltProcessor::clearCalibration(int j)
{
    if (j < 0 || j >= NJ)
        return;
    {
        const juce::ScopedLock l(tablesLock);
        tables[(size_t)j] = CalTable();
    }
    publish(j);
    saveCalibrations();
}

juce::String V0ltProcessor::calMessage() const
{
    const juce::ScopedLock l(planLock);
    return calMsg;
}
std::vector<volt::CalPlan::Point> V0ltProcessor::calPoints() const
{
    const juce::ScopedLock l(planLock);
    return plan.points();
}
int V0ltProcessor::calProgress(int &total) const
{
    const juce::ScopedLock l(planLock);
    total = plan.total();
    return plan.done();
}

void V0ltProcessor::run()
{
    while (!threadShouldExit()) {
        heardEvent.wait(100);
        if (threadShouldExit())
            return;
        if (calSt.load() != CAL_RUNNING)
            continue;
        if (capPhase.load(std::memory_order_acquire) != 3) {
            /* (no audio running: nothing will ever be heard) */
            if (juce::Time::getMillisecondCounterHiRes() - calStartedMs.load() > 45000.0) {
                capPhase.store(0);
                calJack.store(-1);
                calOut.store(0.0f);
                const juce::ScopedLock l(planLock);
                calMsg = "No audio came through. Is the audio engine running (and V0LT's track not frozen or muted)?";
                calSt.store(CAL_FAILED);
            }
            continue;
        }
        capCopy = capBuf;
        Pitch p = detectPitch(capCopy.data(), (int)capCopy.size(), sr);
        int st;
        {
            const juce::ScopedLock l(planLock);
            plan.heard(p);
            calMsg = plan.message();
            st = plan.state();
        }
        if (st == CalPlan::MEASURE) {
            calOut.store(plan.output());
            settleLeft.store((int)(plan.settle() * sr));
            capPhase.store(1, std::memory_order_release);
            continue;
        }
        capPhase.store(0);
        const int j = calJack.load();
        calOut.store(0.0f);
        calJack.store(-1);
        if (st == CalPlan::DONE && j >= 0) {
            CalTable t;
            {
                const juce::ScopedLock l(planLock);
                t = plan.result();
            }
            t.input = calInput.load();
            t.when = juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M").toStdString();
            {
                const juce::ScopedLock l(tablesLock);
                tables[(size_t)j] = t;
            }
            publish(j);
            saveCalibrations();
            calSt.store(CAL_DONE);
        } else
            calSt.store(CAL_FAILED);
    }
}

/* ======================================================================================= setups === */
int V0ltProcessor::getNumPrograms() { return NFACTORY + (int)userSetups.size(); }

const juce::String V0ltProcessor::getProgramName(int i)
{
    if (i >= 0 && i < NFACTORY)
        return FACTORY[i].name;
    if (i >= NFACTORY && i < getNumPrograms())
        return userSetups[(size_t)(i - NFACTORY)].name;
    return {};
}

void V0ltProcessor::factorySetup(int i)
{
    for (int j = 0; j < NJ; ++j) {
        setParam(jparams[(size_t)j][W_MODE], (float)M_OFF);
        setParam(jparams[(size_t)j][W_MUTE], 0.0f);
    }
    FACTORY[i].make([this](int j, int mode, int ch, int sel, std::array<float, 3> k, bool sw) {
        auto &P = jparams[(size_t)j];
        setParam(P[W_MODE], (float)mode);
        (*modeCache)[(size_t)j].store(mode);
        setParam(P[W_CH], (float)ch);
        setParam(P[W_SEL], (float)sel);
        for (int q = 0; q < 3; ++q)
            setParam(P[(size_t)(W_A + q)], k[(size_t)q]);
        setParam(P[W_SW], sw ? 1.0f : 0.0f);
        setParam(P[W_MUTE], 0.0f);
    });
}

void V0ltProcessor::setCurrentProgram(int i)
{
    if (i < 0 || i >= getNumPrograms())
        return;
    currentSetup.store(i);
    if (i < NFACTORY)
        factorySetup(i);
    else
        applySetupXml(userSetups[(size_t)(i - NFACTORY)].xml);
    for (int j = 0; j < NJ; ++j)
        (*modeCache)[(size_t)j].store(modeOf(j));
}

juce::File V0ltProcessor::setupFolder()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("V0LT").getChildFile("Setups");
}

void V0ltProcessor::loadUserSetups()
{
    userSetups.clear();
    auto dir = setupFolder();
    if (!dir.isDirectory())
        return;
    auto files = dir.findChildFiles(juce::File::findFiles, false, "*.v0lt");
    files.sort();
    for (auto &f : files) {
        auto x = juce::parseXML(f);
        if (x == nullptr || !x->hasTagName("V0LTSETUP"))
            continue;
        userSetups.push_back({x->getStringAttribute("name", f.getFileNameWithoutExtension()), f.loadFileAsString()});
    }
}

juce::String V0ltProcessor::setupXml()
{
    juce::XmlElement x("V0LTSETUP");
    for (int j = 0; j < NJ; ++j)
        for (int w = 0; w < 8; ++w) {
            auto *p = jparams[(size_t)j][(size_t)w];
            x.setAttribute(jid(j, WHAT[w]), p->convertFrom0to1(p->getValue()));
        }
    return x.toString();
}

void V0ltProcessor::applySetupXml(const juce::String &xml)
{
    auto x = juce::parseXML(xml);
    if (x == nullptr)
        return;
    for (int j = 0; j < NJ; ++j)
        for (int w = 0; w < 8; ++w)
            if (x->hasAttribute(jid(j, WHAT[w])))
                setParam(jparams[(size_t)j][(size_t)w], (float)x->getDoubleAttribute(jid(j, WHAT[w])));
}

int V0ltProcessor::saveSetup(const juce::String &name)
{
    auto dir = setupFolder();
    if (!dir.createDirectory())
        return -1;
    juce::String clean = name.trim().isEmpty() ? juce::String("MY SETUP") : name.trim().toUpperCase();
    auto x = juce::parseXML(setupXml());
    x->setAttribute("name", clean);
    auto f = dir.getChildFile(juce::File::createLegalFileName(clean) + ".v0lt");
    if (!x->writeTo(f))
        return -1;
    loadUserSetups();
    for (int i = 0; i < (int)userSetups.size(); ++i)
        if (userSetups[(size_t)i].name == clean) {
            currentSetup.store(NFACTORY + i);
            return NFACTORY + i;
        }
    return -1;
}

/* ======================================================================================== state === */
void V0ltProcessor::getStateInformation(juce::MemoryBlock &dest)
{
    auto st = apvts.copyState();
    st.setProperty("setup", currentSetup.load(), nullptr);
    st.setProperty("calInput", calInput.load(), nullptr);
    st.setProperty("calTarget", calTarget.load(), nullptr);
    st.setProperty("uiScale", (double)uiScale.load(), nullptr);
    st.setProperty("uiScaleSet", uiScaleSet.load(), nullptr);
    std::unique_ptr<juce::XmlElement> x(st.createXml());
    copyXmlToBinary(*x, dest);
}

void V0ltProcessor::setStateInformation(const void *data, int size)
{
    std::unique_ptr<juce::XmlElement> x(getXmlFromBinary(data, size));
    if (x == nullptr || !x->hasTagName(apvts.state.getType()))
        return;
    auto st = juce::ValueTree::fromXml(*x);
    apvts.replaceState(st);
    /* (every parameter set from the state as it was saved, also those whose stored value looks unchanged - a switch
     * the host left between its two positions would otherwise stay there) */
    for (auto *p : getParameters())
        if (auto *rp = dynamic_cast<juce::RangedAudioParameter *>(p)) {
            auto child = st.getChildWithProperty("id", rp->paramID);
            if (child.isValid() && child.hasProperty("value"))
                rp->setValueNotifyingHost(rp->convertTo0to1((float)(double)child.getProperty("value")));
        }
    currentSetup.store((int)st.getProperty("setup", 0));
    calInput.store(juce::jlimit(0, 1, (int)st.getProperty("calInput", 0)));
    calTarget.store(juce::jlimit(0, NJ - 1, (int)st.getProperty("calTarget", 0)));
    if (st.hasProperty("uiScale")) {
        uiScale.store((float)(double)st.getProperty("uiScale"));
        uiScaleSet.store((bool)st.getProperty("uiScaleSet", false));
    }
    for (int j = 0; j < NJ; ++j)
        (*modeCache)[(size_t)j].store(modeOf(j));
}

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() { return new V0ltProcessor(); }
