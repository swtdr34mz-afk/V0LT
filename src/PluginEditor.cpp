/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
#include "PluginEditor.h"
#include "WindowSize.h"

namespace vui
{
juce::Rectangle<float> Bar::box(int b) const
{
    static const float X[NB][2] = {{14, 40}, {60, 40}, {110, 360}, {482, 80}, {1486, 46}, {1540, 46}};
    return {X[b][0], 7.0f, X[b][1], (float)H - 14.0f};
}

void Bar::timerCallback()
{
    int n = proc.getCurrentProgram();
    auto t = juce::String(n + 1).paddedLeft('0', 2) + "  " + proc.getProgramName(n);
    bool armed = proc.apvts.getParameter("arm")->getValue() > 0.5f;
    if (t != shown || armed != armedShown) {
        shown = t;
        armedShown = armed;
        repaint();
    }
}

void Bar::paint(juce::Graphics &g)
{
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff15171a), 0, 0, juce::Colour(0xff0b0c0e), 0, (float)H, false));
    g.fillAll();
    g.setColour(juce::Colour(0xff00d4ff).withAlpha(0.35f));
    g.fillRect(0.0f, (float)H - 1.0f, (float)getWidth(), 1.0f);
    auto mouse = getMouseXYRelative().toFloat();
    for (int b = 0; b < NB; ++b) {
        auto r = box(b);
        bool over = isMouseOver() && r.contains(mouse);
        if (b == B_SETUP) {
            g.setColour(juce::Colour(0xff16181e));
            g.fillRoundedRectangle(r, 5.0f);
            g.setColour(juce::Colour(0xff00d4ff).withAlpha(over ? 0.8f : 0.45f));
            g.drawRoundedRectangle(r.reduced(0.5f), 5.0f, 1.2f);
            g.setColour(col::OLED);
            g.setFont(font(21.0f, 2));
            g.drawFittedText(shown, r.reduced(14, 0).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
            g.setColour(col::OLED_DIM);
            g.setFont(font(16.0f, 1));
            g.drawText(juce::String::fromUTF8("\xe2\x96\xbe"), r.removeFromRight(28.0f), juce::Justification::centred);
            continue;
        }
        g.setColour(juce::Colour(0xff00d4ff).withAlpha(over ? 0.14f : 0.05f));
        g.fillRoundedRectangle(r, 5.0f);
        g.setColour(juce::Colour(0xff00d4ff).withAlpha(over ? 0.9f : 0.5f));
        g.drawRoundedRectangle(r.reduced(0.5f), 5.0f, 1.2f);
        g.setColour(col::PRINT);
        g.setFont(font(19.0f, 2));
        juce::String t = b == B_PREV ? juce::String::fromUTF8("\xe2\x97\x80") : b == B_NEXT ? juce::String::fromUTF8("\xe2\x96\xb6") : b == B_SAVE ? "SAVE" : b == B_SMALLER ? "A-" : "A+";
        g.drawFittedText(t, r.toNearestInt(), juce::Justification::centred, 1, 0.8f);
    }
    g.setColour(col::ORANGE);
    g.setFont(font(16.0f, 2));
    g.drawText("SETUP", juce::Rectangle<float>(578, 0, 60, (float)H), juce::Justification::centredLeft);
    g.drawText("SIZE", juce::Rectangle<float>(1410, 0, 66, (float)H), juce::Justification::centredRight);
    g.setColour(juce::Colour(0xff8d949c));
    g.setFont(font(15.0f, 1));
    g.drawText("click a module's name to zoom in  " + juce::String::fromUTF8("\xc2\xb7") + "  right-click a knob for MIDI learn",
               juce::Rectangle<float>(640, 0, 420, (float)H), juce::Justification::centredLeft);
    /* the outputs' state, where it is always seen */
    auto st = juce::Rectangle<float>(1100, 9, 200, (float)H - 18);
    g.setColour(armedShown ? juce::Colour(0xffff3b2a) : juce::Colour(0xff3a3d42));
    g.fillEllipse(juce::Rectangle<float>(10, 10).withCentre({st.getX() + 8, st.getCentreY()}));
    g.setColour(armedShown ? col::PRINT : juce::Colour(0xff8d949c));
    g.setFont(font(17.0f, 2));
    g.drawText(armedShown ? "OUTPUTS LIVE" : "OUTPUTS SAFE (0 V)", st.withTrimmedLeft(20), juce::Justification::centredLeft);
}

void Bar::setupMenu()
{
    juce::PopupMenu m;
    int cur = proc.getCurrentProgram();
    const int nUser = (int)proc.userSetups.size();
    const int nFactory = proc.getNumPrograms() - nUser;
    m.addSectionHeader("FACTORY SETUPS");
    for (int i = 0; i < nFactory; ++i)
        m.addItem(1 + i, juce::String(i + 1).paddedLeft('0', 2) + "  " + proc.getProgramName(i), true, cur == i);
    m.addSeparator();
    m.addSectionHeader("YOUR SETUPS");
    if (nUser == 0)
        m.addItem(-1, "(none yet: SAVE makes one)", false);
    for (int i = 0; i < nUser; ++i) {
        int n = nFactory + i;
        m.addItem(1 + n, juce::String(n + 1).paddedLeft('0', 2) + "  " + proc.getProgramName(n), true, cur == n);
    }
    m.addSeparator();
    m.addItem(10000, "Open the setups folder");
    m.addItem(10001, "Read the setups folder again");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(box(B_SETUP).toNearestInt())),
                    [this, here = juce::Component::SafePointer<juce::Component>(this)](int r) {
                        if (r == 0 || here == nullptr) return;   /* (nothing chosen, or the window was closed under the open menu: this is gone) */
                        if (r == 10000) {
                            auto f = V0ltProcessor::setupFolder();
                            f.createDirectory();
                            f.startAsProcess();
                        } else if (r == 10001)
                            proc.loadUserSetups();
                        else if (r >= 1)
                            proc.setCurrentProgram(r - 1);
                        timerCallback();
                    });
}

void Bar::saveDialog()
{
    dialog = std::make_unique<juce::AlertWindow>("SAVE SETUP", "What every jack does (mode, channel, voice, knobs, switch), as your own setup:",
                                                 juce::MessageBoxIconType::NoIcon);
    juce::String suggest = proc.getProgramName(proc.getCurrentProgram());
    dialog->addTextEditor("name", suggest.startsWith("MY ") ? suggest : "MY " + suggest, "Name");
    dialog->addButton("SAVE", 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    dialog->enterModalState(true, juce::ModalCallbackFunction::create([this](int r) {
        if (r == 1 && dialog) {
            if (proc.saveSetup(dialog->getTextEditorContents("name")) < 0)
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "SAVE SETUP",
                                                       "Could not write into " + V0ltProcessor::setupFolder().getFullPathName());
        }
        timerCallback();
    }), false);
}

void Bar::mouseDown(const juce::MouseEvent &e)
{
    int b = -1;
    for (int i = 0; i < NB; ++i)
        if (box(i).contains(e.position))
            b = i;
    int n = proc.getNumPrograms();
    switch (b) {
    case B_PREV: proc.setCurrentProgram((proc.getCurrentProgram() + n - 1) % n); break;
    case B_NEXT: proc.setCurrentProgram((proc.getCurrentProgram() + 1) % n); break;
    case B_SETUP: setupMenu(); break;
    case B_SAVE: saveDialog(); break;
    case B_SMALLER: if (onSize) onSize(-0.1f); break;
    case B_BIGGER: if (onSize) onSize(0.1f); break;
    default: break;
    }
    timerCallback();
    repaint();
}
} // namespace vui

V0ltEditor::V0ltEditor(V0ltProcessor &p) : AudioProcessorEditor(p), proc(p), panel(p)
{
    addAndMakeVisible(bar);
    addAndMakeVisible(holder);
    holder.addAndMakeVisible(panel);
    zoom = std::make_unique<szoom::Driver>(holder, panel, (float)vui::Panel::W, (float)vui::Panel::H, vui::col::ORANGE, juce::Colour(0xffe9e3d6),
                                           &panel.sharp);
    zoom->setSections(panel.zoomSections());
    const double W = vui::Panel::W, H = vui::Panel::H + vui::Bar::H;
    auto area = juce::Rectangle<int>(0, 0, 1920, 1080);
    if (auto *d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        area = d->userArea;
    /* at most the screen; the very first time its own size, smaller where that takes too much of the screen */
    double fit = juce::jlimit(0.4, 2.0, juce::jmin((area.getWidth() - 40) / W, (area.getHeight() - 90) / H));
    double first = juce::jlimit(0.4, fit, juce::jmin(1.0, area.getWidth() * 0.78 / W, area.getHeight() * 0.74 / H));
    const double kept = (double)proc.uiScale.load();
    const bool keptSet = proc.uiScaleSet.load();
    setResizable(true, true);
    setResizeLimits((int)(W * 0.4), (int)(H * 0.4), (int)(W * fit), (int)(H * fit));
    if (auto *c = getConstrainer())
        c->setFixedAspectRatio(W / H);
    double s = keptSet ? kept : winsize::last(first);
    s = juce::jlimit(0.4, fit, s);
    bar.onSize = [this, fit](float d) {
        double sc = juce::jlimit(0.4, fit, (double)getWidth() / vui::Panel::W + d);
        setSize((int)std::lround(vui::Panel::W * sc), (int)std::lround((vui::Panel::H + vui::Bar::H) * sc));
    };
    sized = true;
    setSize((int)std::lround(W * s), (int)std::lround(H * s));
}

V0ltEditor::~V0ltEditor() { winsize::remember((double)proc.uiScale.load()); }

void V0ltEditor::resized()
{
    float s = (float)getWidth() / (float)vui::Panel::W;
    int barH = (int)std::lround(vui::Bar::H * s);
    bar.setTransform(juce::AffineTransform::scale(s));
    bar.setBounds(0, 0, vui::Panel::W, vui::Bar::H);
    holder.setBounds(0, barH, getWidth(), juce::jmax(1, getHeight() - barH));
    panel.setBounds(0, 0, vui::Panel::W, vui::Panel::H);
    if (zoom)
        zoom->resized();
    if (!sized)
        return;
    proc.uiScale = s;
    proc.uiScaleSet = true;
    winsize::remember((double)s);
}

juce::AudioProcessorEditor *V0ltProcessor::createEditor() { return new V0ltEditor(*this); }
