/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
/* V0LT as a plugin (VST3, AU on the Mac, LV2 on Linux) and a standalone app: MIDI in, eight control voltages out
 * on four stereo outputs (OUT 1-2 ... OUT 7-8), one input (CAL IN) to listen to a VCO while calibrating.
 *
 * Its parameters (the host's: automation, MIDI learn, saved with the project) are each jack's mode, channel, voice,
 * three knobs, switch and mute, and the global ARM, interface scale, 0 V note, bend range, RUN and TEMPO. The setups
 * (the DAW's programs) are the factory ones and the user's own (Documents/V0LT/Setups). The calibrations belong to
 * the rig, not to a project: they are kept in the shared SWTD AUDIO settings folder and every V0LT uses them. */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>
#include "Engine.h"

class V0ltProcessor : public juce::AudioProcessor, private juce::Thread
{
public:
    V0ltProcessor();
    ~V0ltProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
    void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor *createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "V0LT"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    /* the setups (the DAW's programs): the factory ones, then the user's own */
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentSetup.load(); }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String &) override {}
    static juce::File setupFolder();
    void loadUserSetups();
    int saveSetup(const juce::String &name);   /* the jacks as they are now: its program number (-1: failed) */
    struct UserSetup {
        juce::String name;
        juce::String xml;
    };
    std::vector<UserSetup> userSetups;

    void getStateInformation(juce::MemoryBlock &destData) override;
    void setStateInformation(const void *data, int sizeInBytes) override;

    std::shared_ptr<std::array<std::atomic<int>, volt::NJ>> modeCache;   /* (the knobs' texts read the mode here) */
    juce::AudioProcessorValueTreeState apvts;
    /* a jack's parameter: what is "mode", "ch", "sel", "a", "b", "c", "sw", "mute" */
    juce::RangedAudioParameter *jp(int j, const char *what) const;
    static juce::String jid(int j, const char *what) { return "o" + juce::String(j + 1) + "_" + what; }
    int modeOf(int j) const;
    float knobOf(int j, int k) const;
    /* set a parameter from the panel, as a whole gesture */
    void setParam(juce::RangedAudioParameter *p, float plainValue);
    /* a new mode for a jack: its knobs where that mode starts */
    void chooseMode(int j, int mode);

    /* ------------------------------------------------------------------------ the calibration --- */
    enum CalState { CAL_IDLE, CAL_RUNNING, CAL_DONE, CAL_FAILED };
    /* start measuring jack j (the VCO heard on input channel calInput); false (and why) when it cannot */
    bool startCalibration(int j, juce::String &why);
    void stopCalibration();
    void clearCalibration(int j);
    std::atomic<int> calInput{0};           /* CAL IN: 0 left, 1 right */
    std::atomic<int> calTarget{0};          /* the jack the panel's CALIBRATE measures */
    int calState() const { return calSt.load(); }
    int calJackRunning() const { return calJack.load(); }
    juce::String calMessage() const;
    std::vector<volt::CalPlan::Point> calPoints() const;
    int calProgress(int &total) const;
    volt::CalTable calTable(int j) const;   /* (a copy: the message thread's) */
    float scaleVolts(bool audioThread = false) const;   /* the interface's full scale for jacks without their own calibration */
    bool scaleMeasured() const;
    std::atomic<float> inLevel{0.0f};       /* CAL IN, the chosen channel: its peak */

    /* ---------------------------------------------------------------------------- what the panel shows --- */
    std::array<std::atomic<float>, volt::NJ> volts{};
    std::array<std::atomic<uint32_t>, volt::NJ> activity{};
    std::atomic<int> clockSource{0};
    std::atomic<double> bpmNow{120.0}, ppqNow{0.0};
    std::atomic<bool> midiClockSeen{false};
    std::atomic<uint32_t> midiSeen{0};
    std::atomic<int> outChannels{8};        /* the outputs the host gives V0LT (fewer: some jacks go nowhere) */
    std::atomic<bool> inputConnected{true};
    std::atomic<float> uiScale{0.75f};
    std::atomic<bool> uiScaleSet{false};
    bool isStandalone() const { return wrapperType == wrapperType_Standalone; }
    bool virtualPortOpen() const { return virtualIn != nullptr; }

    /* the self test's look inside */
    volt::Settings currentSettings(bool audioThread = false) const;

private:
    void run() override;   /* the calibration's listening thread */
    void loadCalibrations();
    void saveCalibrations();
    static juce::File calFile();
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout(std::shared_ptr<std::array<std::atomic<int>, volt::NJ>> modes);
    void applySetupXml(const juce::String &xml);
    juce::String setupXml();
    void factorySetup(int i);

    std::array<std::array<juce::RangedAudioParameter *, 8>, volt::NJ> jparams{};
    juce::RangedAudioParameter *pArm = nullptr, *pIface = nullptr, *pFs = nullptr, *pRoot = nullptr, *pBend = nullptr,
                               *pRun = nullptr, *pTempo = nullptr;
    std::atomic<int> currentSetup{0};

    volt::Engine engine;
    double sr = 48000.0;
    std::vector<std::vector<float>> outBuf;
    std::vector<volt::Event> events;

    /* the calibrations: the message thread's tables (with their dates), and the audio thread's copies, handed over
     * under the lock */
    std::array<volt::CalTable, volt::NJ> tables, pending, live;
    std::array<std::atomic<bool>, volt::NJ> pendingNew{};
    juce::SpinLock calLock;
    mutable juce::CriticalSection tablesLock;   /* (tables: the message thread and the calibration's thread) */
    void publish(int j);

    /* a calibration running */
    std::atomic<int> calSt{CAL_IDLE}, calJack{-1};
    volt::CalPlan plan;
    mutable juce::CriticalSection planLock;
    juce::String calMsg;
    std::vector<float> capBuf, capCopy;
    std::atomic<int> capPhase{0};           /* 0 off, 1 settling, 2 listening, 3 heard */
    std::atomic<int> settleLeft{0};
    int capPos = 0, capLen = 0;
    std::atomic<float> calOut{0.0f};
    std::atomic<double> calStartedMs{0.0};
    juce::WaitableEvent heardEvent;

    /* the standalone app's own MIDI input, "V0LT" (macOS, Linux): BR41NROD and other apps play it like a device */
    struct VirtualIn : juce::MidiInputCallback {
        juce::MidiMessageCollector *collector = nullptr;
        void handleIncomingMidiMessage(juce::MidiInput *, const juce::MidiMessage &m) override
        {
            if (collector != nullptr)
                collector->addMessageToQueue(m);
        }
    } virtualCb;
    juce::MidiMessageCollector collector;
    std::unique_ptr<juce::MidiInput> virtualIn;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(V0ltProcessor)
};
