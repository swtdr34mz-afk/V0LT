/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
/* V0ltShot: pictures of the editor (PNGs) without a window - the whole editor, and each section zoomed - and the
 * processor's self test:
 *   V0ltShot out.png [scale]            the editor
 *   V0ltShot --zoom <prefix> [scale]    every section as the zoom shows it (<prefix>-out1.png ...)
 *   V0ltShot --film <dir> [width]      the film's frames (four chapters, 16 s at 25 fps)
 *   V0ltShot --selftest                 the setups, MIDI to volts, ARM, the state's round trip, the layouts, and a whole
 *                                       calibration through the processor against a simulated interface and VCO */
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include <cmath>
#include <cstdlib>

static void setEnv(const char *k, const juce::String &v)
{
#if JUCE_WINDOWS
    _putenv_s(k, v.toRawUTF8());
#else
    ::setenv(k, v.toRawUTF8(), 1);
#endif
}

using namespace volt;
static int fails = 0;
#define CHECK(c, ...)                                                                                                       \
    do {                                                                                                                    \
        if (!(c)) {                                                                                                         \
            ++fails;                                                                                                        \
            std::printf("FAIL %d: ", __LINE__);                                                                             \
            std::printf(__VA_ARGS__);                                                                                       \
            std::printf("\n");                                                                                              \
        }                                                                                                                   \
    } while (0)

/* the rig: an interface whose full scale is fs volts, a VCO (1 V/oct, f0 at 0 V) heard on CAL IN L */
struct Vco {
    double fs = 8.0, f0 = 110.0, phase = 0.0, sr = 48000.0;
    double hz(float d) const { return f0 * std::pow(2.0, d * fs); }
};

static int selftest()
{
    auto calFile = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("v0lt-selftest-cal.txt");
    calFile.deleteFile();
    setEnv("V0LT_CAL_FILE", calFile.getFullPathName()); /* (not the user's) */
    auto p = std::make_unique<V0ltProcessor>();
    /* layouts: 4 stereo outs with or without the input; aux outs may be off; never mono outs */
    {
        auto l = p->getBusesLayout();
        CHECK(p->checkBusesLayoutSupported(l), "the default layout");
        l.inputBuses.getReference(0) = juce::AudioChannelSet::disabled();
        CHECK(p->checkBusesLayoutSupported(l), "no input");
        l.outputBuses.getReference(3) = juce::AudioChannelSet::disabled();
        CHECK(p->checkBusesLayoutSupported(l), "fewer outputs");
        l.outputBuses.getReference(0) = juce::AudioChannelSet::mono();
        CHECK(!p->checkBusesLayoutSupported(l), "a mono main output refused");
    }
    /* the setups */
    for (int i = 0; i < p->getNumPrograms(); ++i) {
        p->setCurrentProgram(i);
        int used = 0;
        for (int j = 0; j < NJ; ++j)
            used += p->modeOf(j) != M_OFF;
        CHECK(used == NJ, "setup %d (%s) uses every jack: %d", i, p->getProgramName(i).toRawUTF8(), used);
    }
    p->setCurrentProgram(0);   /* MONO VOICE: 1 pitch, 2 gate ... */
    const double sr = 48000.0;
    const int bs = 512;
    p->setPlayConfigDetails(2, 8, sr, bs);
    p->prepareToPlay(sr, bs);
    juce::AudioBuffer<float> buf(8, bs);
    juce::MidiBuffer midi;
    auto block = [&](std::function<void(juce::MidiBuffer &)> m = nullptr, const float *inL = nullptr) {
        buf.clear();
        if (inL != nullptr)
            buf.copyFrom(0, 0, inL, bs);
        midi.clear();
        if (m)
            m(midi);
        p->processBlock(buf, midi);
    };
    block([](juce::MidiBuffer &m) { m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), 10); });
    CHECK(buf.getMagnitude(0, bs) == 0.0f && buf.getMagnitude(1, bs) == 0.0f, "SAFE: nothing out");
    p->setParam(p->apvts.getParameter("iface"), 1.0f);   /* +-10 V */
    p->setParam(p->apvts.getParameter("arm"), 1.0f);
    block();
    CHECK(std::fabs(buf.getSample(1, 100) - 0.5f) < 1e-5f, "ARMED: the gate at 5 V: %f", buf.getSample(1, 100));
    CHECK(std::fabs(buf.getSample(0, 100) - 0.1f) < 1e-5f, "the pitch: C4 = +1 V: %f", buf.getSample(0, 100));
    block([](juce::MidiBuffer &m) { m.addEvent(juce::MidiMessage::noteOff(1, 60), 0); });
    CHECK(buf.getSample(1, 300) == 0.0f, "gate off");
    /* the state, round trip */
    juce::MemoryBlock a, b;
    p->getStateInformation(a);
    {
        auto q = std::make_unique<V0ltProcessor>();
        q->setStateInformation(a.getData(), (int)a.getSize());
        q->getStateInformation(b);
    }
    CHECK(a == b, "the state comes back the same");

    /* a whole calibration: OUT 1 into the VCO's 1 V/oct, the VCO into CAL IN L */
    Vco vco;
    juce::String why;
    CHECK(p->startCalibration(0, why), "calibration starts (%s)", why.toRawUTF8());
    std::vector<float> in((size_t)bs);
    double phase = 0.0;
    float lastOut = 0.0f;
    int blocks = 0;
    while (p->calState() == V0ltProcessor::CAL_RUNNING && blocks < 5000) {
        /* the VCO plays what OUT 1 put out in the block before (an interface's round trip) */
        const double f = vco.hz(lastOut);
        for (int i = 0; i < bs; ++i) {
            in[(size_t)i] = (float)(0.4 * (2.0 * phase - 1.0));
            phase += f / sr;
            phase -= std::floor(phase);
        }
        block(nullptr, in.data());
        lastOut = buf.getSample(0, bs - 1);
        ++blocks;
        juce::Thread::sleep(0);
        /* (the listening thread: give it the time a real block would) */
        for (int w = 0; w < 200 && p->calState() == V0ltProcessor::CAL_RUNNING; ++w) {
            juce::Thread::sleep(1);
            if (w > 2)
                break;
        }
    }
    auto t = p->calTable(0);
    CHECK(p->calState() == V0ltProcessor::CAL_DONE && t.valid, "calibrated in %d blocks: %s", blocks, p->calMessage().toRawUTF8());
    if (t.valid) {
        CHECK(std::fabs(t.fullScale() - vco.fs) < 0.05f, "the interface's full scale measured: %.3f V", t.fullScale());
        /* TUNED: A4 comes out at 440 Hz, C3 at 130.81 */
        p->setParam(p->jp(0, "sw"), 0.0f);
        block();
        block([](juce::MidiBuffer &m) { m.addEvent(juce::MidiMessage::noteOn(1, 69, (juce::uint8)100), 0); });
        double f = vco.hz(buf.getSample(0, 200));
        CHECK(std::fabs(1200.0 * std::log2(f / 440.0)) < 0.5, "A4 in tune: %.3f Hz", f);
        block([](juce::MidiBuffer &m) {
            m.addEvent(juce::MidiMessage::noteOff(1, 69), 0);
            m.addEvent(juce::MidiMessage::noteOn(1, 48, (juce::uint8)100), 1);
        });
        f = vco.hz(buf.getSample(0, 200));
        CHECK(std::fabs(1200.0 * std::log2(f / 130.8128)) < 0.5, "C3 in tune: %.3f Hz", f);
        CHECK(calFile.existsAsFile(), "the calibration kept for the rig");
        auto q = std::make_unique<V0ltProcessor>();
        CHECK(q->calTable(0).valid, "a new V0LT knows it");
    }
    /* a failing one: nothing heard */
    p->setParam(p->jp(1, "mode"), (float)M_PITCH);
    CHECK(p->startCalibration(1, why), "second calibration starts");
    std::vector<float> silence((size_t)bs, 0.0f);
    for (int i = 0; i < 400 && p->calState() == V0ltProcessor::CAL_RUNNING; ++i) {
        block(nullptr, silence.data());
        juce::Thread::sleep(2);
    }
    CHECK(p->calState() == V0ltProcessor::CAL_FAILED, "silence: it fails and says why: %s", p->calMessage().toRawUTF8());
    p->setParam(p->apvts.getParameter("arm"), 0.0f);
    CHECK(!p->startCalibration(0, why), "SAFE: no calibration (%s)", why.toRawUTF8());
    /* the editor opens and closes twice */
    for (int i = 0; i < 2; ++i) {
        std::unique_ptr<juce::AudioProcessorEditor> ed(p->createEditor());
        ed->setSize(1200, 557);
        auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        CHECK(img.getWidth() > 0, "the editor draws");
    }
    p.reset();
    calFile.deleteFile();
    std::printf("%s\n", fails ? "SELFTEST FAILED" : "SELFTEST OK");
    return fails ? 1 : 0;
}

/* a calibration of OUT 1 against the simulated rig (as the self test runs it) */
static void simulateCalibration(V0ltProcessor &p)
{
    Vco vco;
    vco.fs = 7.46;
    juce::String why;
    if (!p.startCalibration(0, why))
        return;
    const int bs = 512;
    juce::AudioBuffer<float> buf(8, bs);
    juce::MidiBuffer midi;
    double phase = 0.0;
    float lastOut = 0.0f;
    for (int b = 0; b < 5000 && p.calState() == V0ltProcessor::CAL_RUNNING; ++b) {
        buf.clear();
        /* (a VCO a little off 1 V/oct at the top, as real ones are) */
        double v = lastOut * vco.fs, f = vco.f0 * std::pow(2.0, v * 1.004 + 0.0012 * v * v);
        for (int i = 0; i < bs; ++i) {
            buf.setSample(0, i, (float)(0.4 * (2.0 * phase - 1.0)));
            phase += f / 48000.0;
            phase -= std::floor(phase);
        }
        midi.clear();
        p.processBlock(buf, midi);
        lastOut = buf.getSample(0, bs - 1);
        juce::Thread::sleep(1);
    }
}

static void prepareShow(V0ltProcessor &proc, int setup, bool cal)
{
    /* a lively state: armed, notes held, the clock running, one jack calibrated */
    proc.setCurrentProgram(setup);
    proc.setParam(proc.apvts.getParameter("arm"), 1.0f);
    proc.setParam(proc.apvts.getParameter("run"), 1.0f);
    proc.setPlayConfigDetails(2, 8, 48000.0, 512);
    proc.prepareToPlay(48000.0, 512);
    if (cal)
        simulateCalibration(proc);
    juce::AudioBuffer<float> buf(8, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < 200; ++i) {
        buf.clear();
        midi.clear();
        if (i == 20)
            midi.addEvent(juce::MidiMessage::noteOn(1, 67, (juce::uint8)104), 0);
        if (i == 30)
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 80), 0);
        proc.processBlock(buf, midi);
    }
}

/* the film for the SWTD AUDIO page: four chapters of four seconds (25 frames a second) - pitch and gates, clocks,
 * modulation, a calibration - as PNG frames into dir (ffmpeg makes the video) */
static int film(const juce::String &dirName, int width)
{
    juce::File dir = juce::File::getCurrentWorkingDirectory().getChildFile(dirName);
    dir.createDirectory();
    juce::File(juce::SystemStats::getEnvironmentVariable("V0LT_CAL_FILE", {})).deleteFile();
    V0ltProcessor proc;
    proc.setPlayConfigDetails(2, 8, 48000.0, 480);
    proc.prepareToPlay(48000.0, 480);
    proc.setParam(proc.apvts.getParameter("arm"), 1.0f);
    proc.setParam(proc.apvts.getParameter("run"), 1.0f);
    proc.setParam(proc.apvts.getParameter("iface"), 0.0f);
    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    auto *ve = dynamic_cast<V0ltEditor *>(ed.get());
    const int W = vui::Panel::W, H = vui::Panel::H + vui::Bar::H;
    ed->setSize(W, H);
    const float scale = (float)width / (float)W;
    juce::AudioBuffer<float> buf(8, 480);
    juce::MidiBuffer midi;
    int frame = 0;
    long long block = 0;
    Vco vco;
    vco.fs = 7.46;
    double phase = 0.0;
    float lastOut = 0.0f;
    bool calStarted = false;
    auto shoot = [&] {
        ve->getPanel().poll();
        auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, scale);
        juce::File f = dir.getChildFile("f" + juce::String(frame).paddedLeft('0', 4) + ".png");
        f.deleteFile();
        juce::FileOutputStream os(f);
        juce::PNGImageFormat().writeImageToStream(img, os);
        ++frame;
    };
    const int arp[8] = {48, 55, 60, 63, 67, 72, 67, 63};
    for (int fr = 0; fr < 400; ++fr) {
        const int chapter = fr / 100, inCh = fr % 100;
        if (inCh == 0) {
            const int setups[4] = {0, 5, 6, 0};
            proc.setCurrentProgram(setups[chapter]);
            if (chapter == 3)
                proc.calTarget.store(0);
        }
        /* a frame: 40 ms of audio, in 4 blocks of 10 ms */
        for (int b = 0; b < 4; ++b, ++block) {
            buf.clear();
            midi.clear();
            if (chapter == 0 && block % 15 == 0) {
                int n = arp[(block / 15) % 8];
                midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
                midi.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8)(70 + (block / 15) % 4 * 15)), 1);
            }
            if (chapter == 0)
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, (int)(64 + 60 * std::sin(block * 0.02))), 2);
            if (chapter == 2) {
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, (int)(64 + 60 * std::sin(block * 0.03))), 0);
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 71, (int)(64 + 60 * std::sin(block * 0.017 + 1.0))), 0);
                midi.addEvent(juce::MidiMessage::pitchWheel(1, (int)(8192 + 6000 * std::sin(block * 0.05))), 0);
                midi.addEvent(juce::MidiMessage::channelPressureChange(1, (int)(64 + 60 * std::sin(block * 0.023))), 0);
            }
            if (chapter == 3) {
                if (!calStarted) {
                    juce::String why;
                    calStarted = proc.startCalibration(0, why);
                }
                /* (the calibration runs about three times faster than real time here, so it fits the chapter) */
                for (int k = 0; k < 3; ++k) {
                    double v = lastOut * vco.fs, f = vco.f0 * std::pow(2.0, v * 1.004 + 0.0012 * v * v);
                    for (int i = 0; i < 480; ++i) {
                        buf.setSample(0, i, (float)(0.4 * (2.0 * phase - 1.0)));
                        phase += f / 48000.0;
                        phase -= std::floor(phase);
                    }
                    proc.processBlock(buf, midi);
                    midi.clear();
                    lastOut = buf.getSample(0, 479);
                    juce::Thread::sleep(1);
                }
                continue;
            }
            proc.processBlock(buf, midi);
        }
        shoot();
    }
    std::printf("film: %d frames in %s\n", frame, dir.getFullPathName().toRawUTF8());
    return 0;
}

int main(int argc, char **argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 1 && juce::String(argv[1]) == "--selftest")
        return selftest();
    if (argc > 1 && juce::String(argv[1]) == "--film") {
        setEnv("V0LT_CAL_FILE", juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("v0lt-film-cal.txt").getFullPathName());
        return film(argc > 2 ? argv[2] : "film", argc > 3 ? juce::String(argv[3]).getIntValue() : 1280);
    }
    setEnv("V0LT_CAL_FILE", juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("v0lt-shot-cal.txt").getFullPathName());
    juce::File(juce::SystemStats::getEnvironmentVariable("V0LT_CAL_FILE", {})).deleteFile();
    V0ltProcessor proc;
    prepareShow(proc, argc > 3 ? juce::String(argv[3]).getIntValue() : 0, argc > 4 && juce::String(argv[4]) == "cal");
    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    auto *ve = dynamic_cast<V0ltEditor *>(ed.get());
    const int W = vui::Panel::W, H = vui::Panel::H + vui::Bar::H;
    ed->setSize(W, H);
    if (argc > 1 && juce::String(argv[1]) == "--zoom") {
        juce::String prefix = argc > 2 ? argv[2] : "zoom";
        float scale = argc > 3 ? (float)juce::String(argv[3]).getDoubleValue() : 2.0f;
        auto secs = ve->getPanel().zoomSections();
        const char *names[] = {"out1", "out2", "out3", "out4", "out5", "out6", "out7", "out8", "output", "clock", "calibrate"};
        for (size_t i = 0; i < secs.size(); ++i) {
            auto r = secs[i].area.expanded(8.0f).getIntersection({0, 0, (float)vui::Panel::W, (float)vui::Panel::H});
            auto &pn = ve->getPanel();
            pn.sharp.r = r;
            pn.sharp.rel = scale;
            pn.sharp.cache = {};
            pn.sharp.cacheDensity = 0.0f;
            auto img = pn.createComponentSnapshot(r.getSmallestIntegerContainer(), true, scale);
            juce::File f(juce::File::getCurrentWorkingDirectory().getChildFile(prefix + "-" + names[i] + ".png"));
            f.deleteFile();
            juce::FileOutputStream os(f);
            juce::PNGImageFormat().writeImageToStream(img, os);
            std::printf("wrote %s\n", f.getFullPathName().toRawUTF8());
        }
        return 0;
    }
    float scale = argc > 2 ? (float)juce::String(argv[2]).getDoubleValue() : 1.0f;
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, scale);
    juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile(argc > 1 ? argv[1] : "v0lt.png");
    out.deleteFile();
    juce::FileOutputStream os(out);
    bool ok = juce::PNGImageFormat().writeImageToStream(img, os);
    std::printf("%s %s (%dx%d)\n", ok ? "wrote" : "FAILED", out.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
    ed.reset();
    return ok ? 0 : 1;
}
