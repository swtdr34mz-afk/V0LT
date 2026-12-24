/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
/* The window: the bar on top (the setup: back / next, its name - a click lists them all -, SAVE, the size A- / A+) and
 * the panel (ui/Panel.h) under it, scaled to the window's width; the window keeps its shape. Its size is kept with the
 * project, and a new instance opens at the size last used (the very first one: as large as the screen allows). The
 * section zoom: a click on a section's name brings it up as large as the window allows, sharp and playable; the X,
 * ESC or a click beside it goes back. */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "SwtdKofi.h"   /* (a copy of swtd-common's) */
#include "PluginProcessor.h"
#include "SectionZoom.h"
#include "ui/Panel.h"
#include "SwtdPicture.h"

namespace vui
{
class Bar : public juce::Component, private juce::Timer
{
public:
    static constexpr int H = 46;
    explicit Bar(V0ltProcessor &p) : proc(p)
    {
        kofi.setBounds(1416, (H - 26) / 2, 26, 26);   /* Ko-fi: in front of SIZE */
        addAndMakeVisible(kofi);
        timerCallback();
        startTimerHz(8);
    }
    swtd::KofiButton kofi;
    void paint(juce::Graphics &) override;
    void mouseDown(const juce::MouseEvent &) override;
    void mouseMove(const juce::MouseEvent &) override { repaint(); }
    void mouseExit(const juce::MouseEvent &) override { repaint(); }
    std::function<void(float)> onSize;

private:
    enum { B_PREV, B_NEXT, B_SETUP, B_SAVE, B_SMALLER, B_BIGGER, NB };
    juce::Rectangle<float> box(int b) const;
    void timerCallback() override;
    void setupMenu();
    void saveDialog();
    V0ltProcessor &proc;
    juce::String shown;
    bool armedShown = false;
    std::unique_ptr<juce::AlertWindow> dialog;
};
} // namespace vui

class V0ltEditor : public juce::AudioProcessorEditor
{
public:
    explicit V0ltEditor(V0ltProcessor &);
    ~V0ltEditor() override;
    void paint(juce::Graphics &g) override { g.fillAll(juce::Colour(0xff0c0d0e)); }
    void resized() override;
    vui::Panel &getPanel() { return panel; }
    szoom::Driver &getZoom() { return *zoom; }

private:
    V0ltProcessor &proc;
    juce::SharedResourcePointer<vui::Shared> shared;
    vui::Bar bar{proc};
    juce::Component holder;
    vui::Panel panel;
    std::unique_ptr<szoom::Driver> zoom;
    juce::TooltipWindow tips{this, 700};
    bool sized = false;
    swtd::SoftWindow softWindow{*this};          /* Windows: drawn in software (SwtdPicture.h) */
};
