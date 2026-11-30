/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
/* The panel: a Eurorack case, drawn as the real thing (Render.h) - eight narrow modules on the rails, one per jack,
 * and a wide SYSTEM module beside them. Graphite anodized aluminium, brushed; screen print in warm white and orange;
 * the jacks with their patch cables in them.
 *
 * An OUT module: its number; the display (the mode, its channel and voice, the voltage now); MODE, CH and MUTE; the
 * three knobs A, B, C - what they do depends on the mode, the little windows beside them say it - and the switch;
 * the LEVEL LED (green above 0 V, red below), CAL (lit when the jack is calibrated); the jack.
 * SYSTEM: OUTPUT (ARM, the interface's scale, the 0 V note, the bend range), CLOCK (where it comes from, RUN and
 * TEMPO), CALIBRATE (which jack, which input, the measured points, CALIBRATE and CLEAR).
 * A right click on any knob or switch opens the host's menu for its parameter (MIDI learn, automation). */
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "../PluginProcessor.h"
#include "../SectionZoom.h"
#include "Render.h"
#include <map>
#include <tuple>

namespace vui
{
class Panel : public juce::Component, private juce::Timer
{
public:
    static constexpr int W = 1600, H = 720;
    explicit Panel(V0ltProcessor &);
    ~Panel() override;
    void paint(juce::Graphics &) override;
    void poll();
    std::vector<szoom::Section> zoomSections() const;
    szoom::Sharp sharp;

    struct Knob;
    struct Switch;
    struct Btn;
    struct Led;
    struct Jack;
    struct Screen;
    struct Screw;

    /* (the snapshot tool: the menus' contents, without showing them) */
    juce::PopupMenu modeMenu(int j);
    juce::PopupMenu channelMenu(int j);

private:
    V0ltProcessor &proc;
    juce::SharedResourcePointer<dfui::Workers> workers;
    juce::Image bg;
    float bgScale = 0.0f, lastDensity = 0.0f;
    bool wasMoving = false;
    std::vector<std::unique_ptr<juce::Component>> parts;
    std::vector<Knob *> knobs;
    std::vector<Switch *> switches;
    std::vector<Btn *> buttons;
    std::vector<Led *> leds;
    std::vector<Jack *> jacks;
    std::vector<Screen *> screens;
    std::vector<Screw *> screws;
    std::vector<dfui::RackModule> modules;
    uint32_t lastAct[volt::NJ] = {};
    juce::uint32 actUntil[volt::NJ] = {};
    juce::String calNote;          /* why CALIBRATE did not start */
    juce::uint32 calNoteUntil = 0;

    void build();
    juce::Image makeBackground(juce::Rectangle<float> area, float sc);
    void timerCallback() override { poll(); }
    void showModeMenu(int j, juce::Component *at);
    void showChannelMenu(int j, juce::Component *at);
    void showScaleMenu(juce::Component *at);
    void paintStripScreen(int j, juce::Graphics &g, juce::Rectangle<float> r);
    void paintSystemScreen(juce::Graphics &g, juce::Rectangle<float> r);
    void paintClockScreen(juce::Graphics &g, juce::Rectangle<float> r);
    void paintCalScreen(juce::Graphics &g, juce::Rectangle<float> r);
    void paintKnobLabel(int j, int k, juce::Graphics &g, juce::Rectangle<float> r);
    void paintSwitchLabel(int j, juce::Graphics &g, juce::Rectangle<float> r);

    template <typename T, typename... A> T *add(A &&...a)
    {
        auto p = std::make_unique<T>(std::forward<A>(a)...);
        T *raw = p.get();
        addAndMakeVisible(*raw);
        parts.push_back(std::move(p));
        return raw;
    }
};

/* the fonts and the switches' pictures, shared by all open windows (let go with the last one) */
struct Shared {
    Shared();
    juce::Typeface::Ptr medium, semi, bold;
    std::map<std::tuple<int, int, int, int>, juce::Image> toggles;
};
juce::Font font(float size, int weight = 1);   /* 0 medium, 1 semibold, 2 bold */

/* the colours */
namespace col
{
const juce::Colour PRINT(0xffe9e3d6);        /* the screen print: warm white */
const juce::Colour PRINT_DIM(0xffa9a397);
const juce::Colour ORANGE(0xffe2803a);       /* V0LT's orange: the outputs' boxes, the headings */
const juce::Colour OLED(0xffd6ecff);         /* the displays: a cool white */
const juce::Colour OLED_DIM(0xff6f8297);
const juce::Colour OLED_HOT(0xffffb36b);
const juce::Colour LED_GREEN(0xff4dff7a), LED_RED(0xffff3b2a), LED_ORANGE(0xffff8a1e), LED_AMBER(0xffffc23a);
} // namespace col
} // namespace vui
