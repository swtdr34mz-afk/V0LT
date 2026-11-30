/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
#include "Panel.h"
#include "BinaryData.h"
#include <cmath>

using namespace volt;
using dfui::shadowMargin;

namespace vui
{
/* The fonts and the switches' pictures: held while a window is open, let go with the last one - never in statics,
 * which live until the host unloads the plugin and are torn down only then (FL Studio once hung there). */
Shared::Shared()
    : medium(juce::Typeface::createSystemTypefaceFor(BinaryData::BarlowCondensedMedium_ttf, BinaryData::BarlowCondensedMedium_ttfSize)),
      semi(juce::Typeface::createSystemTypefaceFor(BinaryData::BarlowCondensedSemiBold_ttf, BinaryData::BarlowCondensedSemiBold_ttfSize)),
      bold(juce::Typeface::createSystemTypefaceFor(BinaryData::BarlowCondensedBold_ttf, BinaryData::BarlowCondensedBold_ttfSize))
{
}

juce::Font font(float size, int weight)
{
    juce::SharedResourcePointer<Shared> sh;
    auto t = weight <= 0 ? sh->medium : weight == 1 ? sh->semi : sh->bold;
    return juce::Font(juce::FontOptions(t).withHeight(size));
}

namespace
{
constexpr float KNOB_ARC = 2.618f;   /* +-150 degrees */
constexpr float STRIP_X0 = dfui::RACK_CHEEK + 4.0f, STRIP_W = 140.0f, STRIP_GAP = 3.0f;
constexpr float SYS_X = STRIP_X0 + 8.0f * (STRIP_W + STRIP_GAP);
constexpr float SYS_W = (float)Panel::W - dfui::RACK_CHEEK - 3.0f - SYS_X;
constexpr float MOD_Y = 3.0f;
/* an OUT module's rows */
constexpr float TITLE_Y = 36.0f, SCREEN_Y = 70.0f, SCREEN_H = 84.0f, BTN_Y = 186.0f;
constexpr float KNOB_Y[3] = {246.0f, 324.0f, 402.0f};
constexpr float SWITCH_Y = 482.0f, LED_Y = 546.0f, JACK_Y = 634.0f;
/* SYSTEM's sections */
constexpr float OUT_TOP = 96.0f, OUT_BOT = 272.0f, CLK_TOP = 284.0f, CLK_BOT = 430.0f, CAL_TOP = 442.0f, CAL_BOT = 680.0f;
constexpr float CAL_SCREEN_H = 118.0f, CAL_ROW = CAL_TOP + 196.0f;

float stripX(int j) { return STRIP_X0 + (float)j * (STRIP_W + STRIP_GAP); }
float physScale(juce::Graphics &g) { return g.getInternalContext().getPhysicalPixelScaleFactor(); }

void text(juce::Graphics &g, const juce::String &s, float cx, float cy, float size, juce::Colour c, int weight = 1, float w = 160.0f)
{
    g.setColour(c);
    g.setFont(font(size, weight));
    g.drawText(s, juce::Rectangle<float>(cx - w * 0.5f, cy - size, w, size * 2.0f), juce::Justification::centred, false);
}
void textL(juce::Graphics &g, const juce::String &s, float x, float cy, float size, juce::Colour c, int weight = 1, float w = 200.0f)
{
    g.setColour(c);
    g.setFont(font(size, weight));
    g.drawText(s, juce::Rectangle<float>(x, cy - size, w, size * 2.0f), juce::Justification::centredLeft, false);
}
void textR(juce::Graphics &g, const juce::String &s, float right, float cy, float size, juce::Colour c, int weight = 1, float w = 200.0f)
{
    g.setColour(c);
    g.setFont(font(size, weight));
    g.drawText(s, juce::Rectangle<float>(right - w, cy - size, w, size * 2.0f), juce::Justification::centredRight, false);
}
juce::String pm(const juce::String &s) { return s.replace("+-", juce::String::fromUTF8("\xc2\xb1")); }

/* the patch cables' colours: one per jack, as a drawer of cables comes */
const juce::Colour CABLE[8] = {juce::Colour(0xffc8402e), juce::Colour(0xffe0b02c), juce::Colour(0xff2f6fc4), juce::Colour(0xff3c9a52),
                               juce::Colour(0xff8a4bb8), juce::Colour(0xffe07a2a), juce::Colour(0xffd8d4cc), juce::Colour(0xff2a2a2c)};
const juce::Colour TINT[9] = {juce::Colour(0xff2f3236), juce::Colour(0xff313337), juce::Colour(0xff2e3135), juce::Colour(0xff303337),
                              juce::Colour(0xff323438), juce::Colour(0xff2f3235), juce::Colour(0xff2e3236), juce::Colour(0xff313438),
                              juce::Colour(0xff292c31)};

void showHostMenu(juce::Component &c, juce::RangedAudioParameter *p)
{
    if (p == nullptr)
        return;
    if (auto *ed = c.findParentComponentOfClass<juce::AudioProcessorEditor>())
        if (auto *ctx = ed->getHostContext())
            if (auto menu = ctx->getContextMenuForParameter(p))
                menu->showNativeMenu(ed->getMouseXYRelative());
}
} // namespace

/* ========================================================================================= Knob === */
/* A knob: a parameter of the host (right click: its menu), or a value of V0LT's own (get / set). Stepped where its
 * mode has a list (the detents spread over 300 degrees). */
struct Panel::Knob : juce::Component, juce::SettableTooltipClient
{
    juce::RangedAudioParameter *param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> att;
    std::function<float()> get;
    std::function<void(float)> set;
    std::function<int()> steps;
    float d;
    dfui::KnobStyle style;
    uint32_t seed;
    float value = 0.0f, dragStart = 0.0f;
    int dragY = 0;
    juce::Image cache;
    float cacheAngle = -100.0f, cacheScale = 0.0f;

    Knob(juce::RangedAudioParameter *p, float cx, float cy, float dia, dfui::KnobStyle st, uint32_t sd) : param(p), d(dia), style(st), seed(sd)
    {
        float m = shadowMargin(d);
        setBounds(juce::Rectangle<float>(cx - d * 0.5f - m, cy - d * 0.5f - m, d + 2 * m, d + 2 * m).getSmallestIntegerContainer());
        if (param != nullptr) {
            att = std::make_unique<juce::ParameterAttachment>(*param, [this](float v) {
                value = param->convertTo0to1(v);
                repaint();
            });
            att->sendInitialUpdate();
        }
    }
    int nSteps() const { return steps ? steps() : 0; }
    float angle() const
    {
        int n = nSteps();
        if (n > 1)
            return ((float)stepOf(value, n) / (float)(n - 1) * 2.0f - 1.0f) * KNOB_ARC;
        return (value * 2.0f - 1.0f) * KNOB_ARC;
    }
    void paint(juce::Graphics &g) override
    {
        const float density = physScale(g);
        float a = angle();
        if (dfui::stale(cache, cacheScale, density) || std::fabs(a - cacheAngle) > 0.004f) {
            const float sc = dfui::madeAt(cache, cacheScale, density);
            cache = dfui::renderKnob(d, style, seed, sc, a);
            cacheAngle = a;
            cacheScale = sc;
        }
        float m = shadowMargin(d);
        g.drawImage(cache, juce::Rectangle<float>(0, 0, d + 2 * m, d + 2 * m).withCentre(getLocalBounds().toFloat().getCentre()));
    }
    bool hitTest(int x, int y) override { return getLocalBounds().toFloat().getCentre().getDistanceFrom({(float)x, (float)y}) < d * 0.6f; }
    void put(float v, bool gesture)
    {
        int n = nSteps();
        if (n > 1)
            v = (float)stepOf(v, n) / (float)(n - 1);
        v = juce::jlimit(0.0f, 1.0f, v);
        if (param != nullptr) {
            if (gesture)
                att->setValueAsPartOfGesture(param->convertFrom0to1(v));
            else
                att->setValueAsCompleteGesture(param->convertFrom0to1(v));
        } else if (set) {
            set(v);
            value = v;
            repaint();
        }
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu()) {
            /* the host's own menu (MIDI learn, automation): never a change of value */
            showHostMenu(*this, param);
            return;
        }
        dragStart = value;
        dragY = e.getScreenY();
        if (att)
            att->beginGesture();
    }
    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu())
            return;
        int n = nSteps();
        float range = n > 1 ? juce::jlimit(60.0f, 600.0f, 18.0f * (float)n) : (e.mods.isShiftDown() ? 900.0f : 220.0f);
        float v = dragStart + (float)(dragY - e.getScreenY()) / range;
        put(v, true);
    }
    void mouseUp(const juce::MouseEvent &e) override
    {
        if (!e.mods.isPopupMenu() && att)
            att->endGesture();
    }
    void mouseDoubleClick(const juce::MouseEvent &e) override
    {
        if (!e.mods.isPopupMenu() && param != nullptr)
            att->setValueAsCompleteGesture(param->convertFrom0to1(param->getDefaultValue()));
    }
    void mouseWheelMove(const juce::MouseEvent &, const juce::MouseWheelDetails &w) override
    {
        int n = nSteps();
        float dir = w.deltaY > 0 ? 1.0f : -1.0f;
        if (w.isReversed)
            dir = -dir;
        float v = n > 1 ? value + dir / (float)(n - 1) : value + dir * juce::jmax(0.01f, std::fabs(w.deltaY) * 0.25f);
        put(v, false);
    }
    void update()
    {
        if (param == nullptr && get) {
            float v = get();
            if (std::fabs(v - value) > 1e-4f) {
                value = v;
                repaint();
            }
        }
    }
};

/* ======================================================================================= Switch === */
/* A bat-handle toggle switch (Render.h: traced, chromed): up or down; a click flips it */
struct Panel::Switch : juce::Component, juce::SettableTooltipClient
{
    juce::RangedAudioParameter *param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> att;
    std::function<int()> get;
    std::function<void(int)> set;
    int pos = 0;
    uint32_t seed;
    float size;
    Switch(juce::RangedAudioParameter *p, float cx, float cy, uint32_t sd, float sz = 1.1f) : param(p), seed(sd), size(sz)
    {
        setBounds(juce::Rectangle<float>(cx - 20.0f * size, cy - 27.0f * size, 40.0f * size, 54.0f * size).getSmallestIntegerContainer());
        if (param != nullptr) {
            att = std::make_unique<juce::ParameterAttachment>(*param, [this](float v) {
                pos = param->convertTo0to1(v) > 0.5f ? 1 : 0;
                repaint();
            });
            att->sendInitialUpdate();
        }
    }
    float shownScale = 0.0f;
    juce::SharedResourcePointer<Shared> shared;
    void paint(juce::Graphics &g) override
    {
        const float want = dfui::bucket(juce::jmin(7.2f, physScale(g) * size));
        if (shownScale <= 0.0f || !dfui::inMotion())
            shownScale = want;
        const int variant = (int)(seed % 3u);
        auto &cache = shared->toggles;
        auto key = std::make_tuple((int)std::lround(shownScale * 20.0f), pos, 2, variant);
        auto it = cache.find(key);
        if (it == cache.end())
            it = cache.emplace(key, dfui::renderToggle(shownScale, pos, 2, variant, juce::Colour(0xff34373b))).first;
        g.drawImage(it->second, juce::Rectangle<float>(40.0f * size, 54.0f * size).withCentre(getLocalBounds().toFloat().getCentre()));
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu()) {
            showHostMenu(*this, param);
            return;
        }
        int want = 1 - pos;
        if (param != nullptr)
            att->setValueAsCompleteGesture(param->convertFrom0to1((float)want));
        else if (set) {
            set(want);
            pos = want;
            repaint();
        }
    }
    void update()
    {
        if (param == nullptr && get) {
            int v = get();
            if (v != pos) {
                pos = v;
                repaint();
            }
        }
    }
};

/* ====================================================================================== Buttons === */
/* a small rectangular rubber button, its legend printed above it; lit: its LED through the rubber */
struct Panel::Btn : juce::Component, juce::SettableTooltipClient
{
    float w, h;
    uint32_t seed;
    juce::Colour litColour;
    std::function<float()> lit;
    std::function<void(juce::Component *)> onDown;
    juce::Image cache;
    float cacheLit = -1.0f, cacheScale = 0.0f, litNow = 0.0f;
    Btn(float cx, float cy, float bw, float bh, uint32_t sd, juce::Colour lc = col::LED_ORANGE) : w(bw), h(bh), seed(sd), litColour(lc)
    {
        float m = shadowMargin(h) + h * 0.35f;
        setBounds(juce::Rectangle<float>(cx - w * 0.5f - m, cy - h * 0.5f - m, w + 2 * m, h + 2 * m).getSmallestIntegerContainer());
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    void paint(juce::Graphics &g) override
    {
        const float density = physScale(g);
        float l = std::round(litNow * 10.0f) / 10.0f;
        if (dfui::stale(cache, cacheScale, density) || std::fabs(l - cacheLit) > 0.01f) {
            const float sc = dfui::madeAt(cache, cacheScale, density);
            cache = dfui::renderRectButton(w, h, seed, sc, litColour, l * 0.85f, true);
            cacheLit = l;
            cacheScale = sc;
        }
        auto ctr = getLocalBounds().toFloat().getCentre();
        g.drawImage(cache, juce::Rectangle<float>((float)cache.getWidth() / cacheScale, (float)cache.getHeight() / cacheScale).withCentre(ctr));
    }
    bool hitTest(int x, int y) override
    {
        auto c = getLocalBounds().toFloat().getCentre();
        return std::fabs((float)x - c.x) < w * 0.65f && std::fabs((float)y - c.y) < h * 0.8f;
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        if (!e.mods.isPopupMenu() && onDown)
            onDown(this);
    }
    void update()
    {
        float l = lit ? lit() : 0.0f;
        if (std::fabs(l - litNow) > 0.05f) {
            litNow = l;
            repaint();
        }
    }
};

/* ========================================================================================== LED === */
struct Panel::Led : juce::Component
{
    float d;
    std::function<float()> level;
    std::function<juce::Colour()> colour;
    juce::Colour shownColour{col::LED_GREEN};
    float shown = -1.0f, cacheScale = 0.0f;
    juce::Image cache;
    Led(float cx, float cy, float dia = 4.6f) : d(dia)
    {
        float s = d * 3.2f;
        setBounds(juce::Rectangle<float>(cx - s * 0.5f, cy - s * 0.5f, s, s).getSmallestIntegerContainer());
        setInterceptsMouseClicks(false, false);
    }
    void paint(juce::Graphics &g) override
    {
        const float density = physScale(g);
        if (cache.isNull() || dfui::stale(cache, cacheScale, density) || std::fabs(cacheLevel - shown) > 0.01f || cacheColour != shownColour) {
            const float sc = dfui::madeAt(cache, cacheScale, density);
            cache = dfui::renderLed(d, shownColour, juce::jmax(0.0f, shown), sc);
            cacheScale = sc;
            cacheLevel = shown;
            cacheColour = shownColour;
        }
        g.drawImage(cache, juce::Rectangle<float>(d * 3.2f, d * 3.2f).withCentre(getLocalBounds().toFloat().getCentre()));
    }
    float cacheLevel = -2.0f;
    juce::Colour cacheColour;
    void update()
    {
        float l = level ? juce::jlimit(0.0f, 1.0f, level()) : 0.0f;
        l = std::round(l * 12.0f) / 12.0f;
        juce::Colour c = colour ? colour() : shownColour;
        if (std::fabs(l - shown) > 0.01f || c != shownColour) {
            shown = l;
            shownColour = c;
            repaint();
        }
    }
};

/* ========================================================================================= Jack === */
struct Panel::Jack : juce::Component
{
    juce::Colour cable;
    uint32_t seed;
    bool plugged = true;
    juce::Image cache;
    float cacheScale = 0.0f;
    bool cachePlugged = false;
    Jack(float cx, float cy, juce::Colour c, uint32_t sd) : cable(c), seed(sd)
    {
        setBounds(juce::Rectangle<float>(cx - dfui::JACK_W * 0.5f, cy - dfui::JACK_CY, dfui::JACK_W, dfui::JACK_H).getSmallestIntegerContainer());
        setInterceptsMouseClicks(false, false);
    }
    void paint(juce::Graphics &g) override
    {
        const float density = physScale(g);
        if (dfui::stale(cache, cacheScale, density) || cachePlugged != plugged) {
            const float sc = dfui::madeAt(cache, cacheScale, density);
            cache = dfui::renderJack(sc, plugged, cable, seed);
            cacheScale = sc;
            cachePlugged = plugged;
        }
        g.drawImage(cache, juce::Rectangle<float>(dfui::JACK_W, dfui::JACK_H));
    }
};

/* ======================================================================================== Screw === */
struct Panel::Screw : juce::Component
{
    uint32_t seed;
    juce::Image cache;
    float cacheScale = 0.0f;
    static constexpr float D = 7.4f;
    Screw(float cx, float cy, uint32_t sd) : seed(sd)
    {
        float s = D + shadowMargin(D);
        setBounds(juce::Rectangle<float>(cx - s * 0.5f, cy - s * 0.5f, s, s).getSmallestIntegerContainer());
        setInterceptsMouseClicks(false, false);
    }
    void paint(juce::Graphics &g) override
    {
        const float density = physScale(g);
        if (dfui::stale(cache, cacheScale, density)) {
            const float sc = dfui::madeAt(cache, cacheScale, density);
            cache = dfui::renderScrew(D, seed, sc);
            cacheScale = sc;
        }
        float s = D + shadowMargin(D);
        g.drawImage(cache, juce::Rectangle<float>(s, s).withCentre(getLocalBounds().toFloat().getCentre()));
    }
};

/* ======================================================================================= Screen === */
/* a display behind glass: what it shows is drawn live (content), the glass's reflection over it */
struct Panel::Screen : juce::Component, juce::SettableTooltipClient
{
    std::function<void(juce::Graphics &, juce::Rectangle<float>)> content;
    std::function<void(const juce::MouseEvent &)> onClick;
    uint32_t seed;
    juce::Image glass;
    float glassScale = 0.0f;
    Screen(juce::Rectangle<float> r, uint32_t sd) : seed(sd) { setBounds(r.getSmallestIntegerContainer()); }
    void paint(juce::Graphics &g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff050607));
        g.fillRoundedRectangle(r, 2.0f);
        if (content)
            content(g, r);
        const float density = physScale(g);
        if (dfui::stale(glass, glassScale, density)) {
            const float sc = dfui::madeAt(glass, glassScale, density);
            glass = dfui::renderGlass(r.getWidth(), r.getHeight(), sc, seed);
            glassScale = sc;
        }
        g.drawImage(glass, r);
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        if (!e.mods.isPopupMenu() && onClick)
            onClick(e);
    }
};

/* ======================================================================================== panel === */
Panel::Panel(V0ltProcessor &p) : proc(p)
{
    setSize(W, H);
    build();
    poll();
    startTimerHz(30);
}

Panel::~Panel() { stopTimer(); }

void Panel::build()
{
    for (int j = 0; j < NJ; ++j)
        modules.push_back({{stripX(j), MOD_Y, STRIP_W, (float)H - 2.0f * MOD_Y}, TINT[j], 101u + (uint32_t)j * 31u});
    modules.push_back({{SYS_X, MOD_Y, SYS_W, (float)H - 2.0f * MOD_Y}, TINT[8], 977u});

    for (int j = 0; j < NJ; ++j) {
        const float x0 = stripX(j);
        const uint32_t sd = 1000u + (uint32_t)j * 97u;
        /* the screws: top left and bottom right (a narrow module's two) */
        screws.push_back(add<Screw>(x0 + 9.0f, 14.0f, sd + 1u));
        screws.push_back(add<Screw>(x0 + STRIP_W - 9.0f, (float)H - 14.0f, sd + 2u));

        auto *scr = add<Screen>(juce::Rectangle<float>(x0 + 10.0f, SCREEN_Y, STRIP_W - 20.0f, SCREEN_H), sd + 3u);
        scr->content = [this, j](juce::Graphics &g, juce::Rectangle<float> r) { paintStripScreen(j, g, r); };
        scr->onClick = [this, j, scr](const juce::MouseEvent &e) {
            if (e.position.y < SCREEN_H * 0.42f)
                showModeMenu(j, scr);
            else
                showChannelMenu(j, scr);
        };
        scr->setMouseCursor(juce::MouseCursor::PointingHandCursor);
        scr->setTooltip("Click the mode to change it, the channel to choose the MIDI channel and voice.");
        screens.push_back(scr);

        auto *bMode = add<Btn>(x0 + 28.0f, BTN_Y, 30.0f, 17.0f, sd + 4u);
        bMode->onDown = [this, j](juce::Component *c) { showModeMenu(j, c); };
        auto *bCh = add<Btn>(x0 + 70.0f, BTN_Y, 30.0f, 17.0f, sd + 5u);
        bCh->onDown = [this, j](juce::Component *c) { showChannelMenu(j, c); };
        auto *bMute = add<Btn>(x0 + 112.0f, BTN_Y, 30.0f, 17.0f, sd + 6u, col::LED_RED);
        bMute->lit = [this, j] { return proc.jp(j, "mute")->getValue() > 0.5f ? 1.0f : 0.0f; };
        bMute->onDown = [this, j](juce::Component *) {
            auto *pm = proc.jp(j, "mute");
            proc.setParam(pm, pm->getValue() > 0.5f ? 0.0f : 1.0f);
        };
        bMode->setTooltip("What this jack puts out: pitch, gate, trigger, velocity, a controller, clock, reset, LFO or envelope.");
        bCh->setTooltip("The MIDI channel it listens to, and the voice (or, for drum triggers, the one note).");
        bMute->setTooltip("Mute: this jack at 0 V.");
        buttons.push_back(bMode);
        buttons.push_back(bCh);
        buttons.push_back(bMute);

        const dfui::KnobStyle styles[3] = {dfui::KS_BLACK_POINTER, dfui::KS_WHITE_ROUND, dfui::KS_ENCODER};
        const float dias[3] = {44.0f, 38.0f, 38.0f};
        const char *w[3] = {"a", "b", "c"};
        for (int k = 0; k < 3; ++k) {
            auto *kn = add<Knob>(proc.jp(j, w[k]), x0 + 36.0f, KNOB_Y[k], dias[k], styles[k], sd + 10u + (uint32_t)k * 7u);
            kn->steps = [this, j, k] { return knobSteps(proc.modeOf(j), k); };
            knobs.push_back(kn);
            auto *lab = add<Screen>(juce::Rectangle<float>(x0 + 66.0f, KNOB_Y[k] - 19.0f, 66.0f, 38.0f), sd + 20u + (uint32_t)k);
            lab->content = [this, j, k](juce::Graphics &g, juce::Rectangle<float> r) { paintKnobLabel(j, k, g, r); };
            lab->setInterceptsMouseClicks(false, false);
            screens.push_back(lab);
        }
        auto *sw = add<Switch>(proc.jp(j, "sw"), x0 + 36.0f, SWITCH_Y, sd + 30u, 1.25f);
        switches.push_back(sw);
        auto *swl = add<Screen>(juce::Rectangle<float>(x0 + 66.0f, SWITCH_Y - 21.0f, 66.0f, 42.0f), sd + 31u);
        swl->content = [this, j](juce::Graphics &g, juce::Rectangle<float> r) { paintSwitchLabel(j, g, r); };
        swl->setInterceptsMouseClicks(false, false);
        screens.push_back(swl);

        /* LEVEL: green above 0 V, red below, as bright as the voltage is high; CAL: green when calibrated, orange
         * while it is measured; MIDI: a flash for every note or pulse */
        auto *lv = add<Led>(x0 + 36.0f, LED_Y, 6.0f);
        lv->level = [this, j] { return std::fabs(proc.volts[(size_t)j].load()) / 6.0f + (std::fabs(proc.volts[(size_t)j].load()) > 0.02f ? 0.08f : 0.0f); };
        lv->colour = [this, j] { return proc.volts[(size_t)j].load() < 0.0f ? col::LED_RED : col::LED_GREEN; };
        auto *cal = add<Led>(x0 + 104.0f, LED_Y, 6.0f);
        cal->level = [this, j] {
            if (proc.calJackRunning() == j)
                return (juce::Time::getMillisecondCounter() / 180u) % 2u ? 1.0f : 0.25f;
            return proc.calTable(j).valid ? 0.75f : 0.0f;
        };
        cal->colour = [this, j] { return proc.calJackRunning() == j ? col::LED_ORANGE : col::LED_GREEN; };
        auto *act = add<Led>(x0 + 124.0f, TITLE_Y + 12.0f, 4.0f);
        act->level = [this, j] { return juce::Time::getMillisecondCounter() < actUntil[j] ? 1.0f : 0.0f; };
        act->colour = [] { return col::LED_AMBER; };
        leds.push_back(lv);
        leds.push_back(cal);
        leds.push_back(act);

        auto *jk = add<Jack>(x0 + 70.0f, JACK_Y, CABLE[j], sd + 40u);
        jacks.push_back(jk);
    }

    /* ---- SYSTEM */
    const float X = SYS_X;
    screws.push_back(add<Screw>(X + 9.0f, 14.0f, 7001u));
    screws.push_back(add<Screw>(X + SYS_W - 9.0f, 14.0f, 7002u));
    screws.push_back(add<Screw>(X + 9.0f, (float)H - 14.0f, 7003u));
    screws.push_back(add<Screw>(X + SYS_W - 9.0f, (float)H - 14.0f, 7004u));

    /* OUTPUT */
    auto *arm = add<Switch>(proc.apvts.getParameter("arm"), X + 46.0f, OUT_TOP + 62.0f, 7101u, 1.3f);
    arm->setTooltip("ARMED: the jacks put their voltages out. SAFE: every jack at 0 V. Route V0LT only to DC-coupled outputs that go to your "
                    "modular - never to speakers or headphones: a held voltage is DC and can damage them.");
    switches.push_back(arm);
    auto *live = add<Led>(X + 46.0f, OUT_TOP + 128.0f, 6.0f);
    live->level = [this] { return proc.apvts.getParameter("arm")->getValue() > 0.5f ? 0.9f : 0.0f; };
    live->colour = [] { return col::LED_RED; };
    leds.push_back(live);
    auto *sys = add<Screen>(juce::Rectangle<float>(X + 100.0f, OUT_TOP + 22.0f, SYS_W - 114.0f, 70.0f), 7102u);
    sys->content = [this](juce::Graphics &g, juce::Rectangle<float> r) { paintSystemScreen(g, r); };
    screens.push_back(sys);
    const float rowY = OUT_TOP + 146.0f;
    auto *bScale = add<Btn>(X + 128.0f, rowY, 34.0f, 18.0f, 7103u);
    bScale->onDown = [this](juce::Component *c) { showScaleMenu(c); };
    bScale->setTooltip(pm("How many volts the interface makes at full scale: measured by CALIBRATE, +-10 V, +-5 V or your own value."));
    buttons.push_back(bScale);
    auto *kFs = add<Knob>(proc.apvts.getParameter("fs"), X + 200.0f, rowY, 34.0f, dfui::KS_BLACK_POINTER, 7104u);
    knobs.push_back(kFs);
    auto *kRoot = add<Knob>(proc.apvts.getParameter("root"), X + 282.0f, rowY, 34.0f, dfui::KS_WHITE, 7105u);
    kRoot->steps = [] { return NROOT; };
    knobs.push_back(kRoot);
    auto *kBend = add<Knob>(proc.apvts.getParameter("bend"), X + 364.0f, rowY, 34.0f, dfui::KS_BLACK_POINTER, 7106u);
    kBend->steps = [] { return 25; };
    knobs.push_back(kBend);

    /* CLOCK */
    auto *clk = add<Screen>(juce::Rectangle<float>(X + 14.0f, CLK_TOP + 24.0f, 236.0f, 80.0f), 7201u);
    clk->content = [this](juce::Graphics &g, juce::Rectangle<float> r) { paintClockScreen(g, r); };
    screens.push_back(clk);
    auto *bRun = add<Btn>(X + 290.0f, CLK_TOP + 52.0f, 38.0f, 20.0f, 7202u, col::LED_GREEN);
    bRun->lit = [this] { return proc.apvts.getParameter("run")->getValue() > 0.5f ? 1.0f : 0.0f; };
    bRun->onDown = [this](juce::Component *) {
        auto *pr = proc.apvts.getParameter("run");
        proc.setParam(pr, pr->getValue() > 0.5f ? 0.0f : 1.0f);
    };
    buttons.push_back(bRun);
    auto *beat = add<Led>(X + 290.0f, CLK_TOP + 100.0f, 5.0f);
    beat->level = [this] {
        if (proc.clockSource.load() == CS_STOPPED)
            return 0.0f;
        double ph = proc.ppqNow.load();
        return ph - std::floor(ph) < 0.18 ? 1.0f : 0.0f;
    };
    beat->colour = [] { return col::LED_AMBER; };
    leds.push_back(beat);
    auto *kTempo = add<Knob>(proc.apvts.getParameter("tempo"), X + 364.0f, CLK_TOP + 70.0f, 46.0f, dfui::KS_ENCODER, 7203u);
    knobs.push_back(kTempo);

    /* CALIBRATE */
    auto *cal = add<Screen>(juce::Rectangle<float>(X + 14.0f, CAL_TOP + 24.0f, SYS_W - 28.0f, CAL_SCREEN_H), 7301u);
    cal->content = [this](juce::Graphics &g, juce::Rectangle<float> r) { paintCalScreen(g, r); };
    screens.push_back(cal);
    const float cy = CAL_ROW;
    auto *kJack = add<Knob>(nullptr, X + 48.0f, cy, 40.0f, dfui::KS_WHITE, 7302u);
    kJack->setTooltip("The jack CALIBRATE measures.");
    kJack->steps = [] { return NJ; };
    kJack->get = [this] { return (float)proc.calTarget.load() / (float)(NJ - 1); };
    kJack->set = [this](float v) { proc.calTarget.store(stepOf(v, NJ)); };
    knobs.push_back(kJack);
    auto *inSw = add<Switch>(nullptr, X + 128.0f, cy, 7303u);
    inSw->get = [this] { return proc.calInput.load(); };
    inSw->set = [this](int v) { proc.calInput.store(v); };
    inSw->setTooltip("The input V0LT listens to the VCO on: left or right of CAL IN.");
    switches.push_back(inSw);
    auto *inLed = add<Led>(X + 184.0f, cy, 5.0f);
    inLed->level = [this] { return juce::jmin(1.0f, proc.inLevel.load() * 4.0f); };
    inLed->colour = [this] { return proc.inLevel.load() > 0.95f ? col::LED_RED : col::LED_GREEN; };
    leds.push_back(inLed);
    auto *bCal = add<Btn>(X + 262.0f, cy, 64.0f, 24.0f, 7304u);
    bCal->lit = [this] {
        if (proc.calState() == V0ltProcessor::CAL_RUNNING)
            return (juce::Time::getMillisecondCounter() / 250u) % 2u ? 1.0f : 0.4f;
        return 0.0f;
    };
    bCal->onDown = [this](juce::Component *) {
        if (proc.calState() == V0ltProcessor::CAL_RUNNING) {
            proc.stopCalibration();
            return;
        }
        juce::String why;
        if (!proc.startCalibration(proc.calTarget.load(), why)) {
            calNote = why;
            calNoteUntil = juce::Time::getMillisecondCounter() + 6000u;
        } else
            calNote = {};
    };
    bCal->setTooltip("Measures the jack chosen with JACK: V0LT puts a few voltages into the VCO and listens to its pitch on CAL IN. "
                     "Takes about 15 seconds. Click again to stop.");
    buttons.push_back(bCal);
    auto *bClear = add<Btn>(X + 352.0f, cy, 40.0f, 20.0f, 7305u);
    bClear->onDown = [this](juce::Component *) {
        int j = proc.calTarget.load();
        if (proc.calTable(j).valid) {
            proc.clearCalibration(j);
            calNote = "OUT " + juce::String(j + 1) + ": calibration cleared.";
            calNoteUntil = juce::Time::getMillisecondCounter() + 4000u;
        }
    };
    buttons.push_back(bClear);
}

/* ===================================================================================== the menus === */
namespace
{
struct MenuLook : juce::LookAndFeel_V4 {
    MenuLook()
    {
        setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff17191c));
        setColour(juce::PopupMenu::textColourId, col::PRINT);
        setColour(juce::PopupMenu::headerTextColourId, col::ORANGE);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, col::ORANGE.withAlpha(0.85f));
        setColour(juce::PopupMenu::highlightedTextColourId, juce::Colour(0xff121314));
    }
    juce::Font getPopupMenuFont() override { return font(17.0f, 1); }
};
} // namespace

juce::PopupMenu Panel::modeMenu(int j)
{
    juce::PopupMenu m;
    m.addSectionHeader("OUT " + juce::String(j + 1) + ": MODE");
    const int cur = proc.modeOf(j);
    for (int i = 0; i < NMODE; ++i)
        m.addItem(1 + i, juce::String(modeName(i)) + "   -   " + modeLong(i), true, cur == i);
    return m;
}

juce::PopupMenu Panel::channelMenu(int j)
{
    juce::PopupMenu m;
    auto *pch = proc.jp(j, "ch");
    auto *psel = proc.jp(j, "sel");
    const int ch = (int)std::lround(pch->convertFrom0to1(pch->getValue()));
    const int sel = (int)std::lround(psel->convertFrom0to1(psel->getValue()));
    const int mode = proc.modeOf(j);
    m.addSectionHeader("OUT " + juce::String(j + 1) + ": MIDI CHANNEL");
    m.addItem(100, "ALL CHANNELS", true, ch == 0);
    juce::PopupMenu chans;
    for (int c = 1; c <= 16; ++c)
        m.addItem(100 + c, "CHANNEL " + juce::String(c), true, ch == c);
    m.addSeparator();
    m.addSectionHeader("VOICE (more than one: the notes are shared out)");
    for (int v = 0; v < NV; ++v)
        m.addItem(200 + v, "VOICE " + juce::String(v + 1), true, sel == v);
    juce::PopupMenu notes;
    for (int oct = 0; oct <= 9; ++oct) {
        juce::PopupMenu o;
        for (int k = 0; k < 12; ++k) {
            int n = oct * 12 + k;
            o.addItem(300 + n, juce::String(noteName(n)) + "  (" + juce::String(n) + ")", true, sel == NV + n);
        }
        notes.addSubMenu("C" + juce::String(oct - 1) + " ...", o, true, juce::Image(), sel >= NV && (sel - NV) / 12 == oct);
    }
    m.addSeparator();
    m.addSubMenu("ONE NOTE ONLY (drum triggers, gates)", notes, mode == M_GATE || mode == M_TRIG, juce::Image(), sel >= NV);
    return m;
}

void Panel::showModeMenu(int j, juce::Component *at)
{
    static MenuLook *look = nullptr;
    juce::ignoreUnused(look);
    auto lf = std::make_shared<MenuLook>();
    auto m = modeMenu(j);
    m.setLookAndFeel(lf.get());
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(at), [this, j, lf](int r) {
        if (r >= 1 && r <= NMODE && r - 1 != proc.modeOf(j))
            proc.chooseMode(j, r - 1);
    });
}

void Panel::showChannelMenu(int j, juce::Component *at)
{
    auto lf = std::make_shared<MenuLook>();
    auto m = channelMenu(j);
    m.setLookAndFeel(lf.get());
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(at), [this, j, lf](int r) {
        if (r >= 100 && r <= 116)
            proc.setParam(proc.jp(j, "ch"), (float)(r - 100));
        else if (r >= 200 && r < 200 + NV)
            proc.setParam(proc.jp(j, "sel"), (float)(r - 200));
        else if (r >= 300 && r < 428)
            proc.setParam(proc.jp(j, "sel"), (float)(NV + r - 300));
    });
}

void Panel::showScaleMenu(juce::Component *at)
{
    auto lf = std::make_shared<MenuLook>();
    juce::PopupMenu m;
    auto *p = proc.apvts.getParameter("iface");
    int cur = (int)std::lround(p->convertFrom0to1(p->getValue()));
    m.addSectionHeader("THE INTERFACE'S OUTPUTS: VOLTS AT FULL SCALE");
    m.addItem(1, "MEASURED  (by CALIBRATE; 10 V until then)", true, cur == 0);
    m.addItem(2, pm("+-10 V  (Expert Sleepers ES-8, ES-9 and the like)"), true, cur == 1);
    m.addItem(3, pm("+-5 V"), true, cur == 2);
    m.addItem(4, "CUSTOM  (the knob beside SCALE)", true, cur == 3);
    m.setLookAndFeel(lf.get());
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(at), [this, lf](int r) {
        if (r >= 1 && r <= 4)
            proc.setParam(proc.apvts.getParameter("iface"), (float)(r - 1));
    });
}

/* ================================================================================= the displays === */
void Panel::paintStripScreen(int j, juce::Graphics &g, juce::Rectangle<float> r)
{
    const int mode = proc.modeOf(j);
    auto *pch = proc.jp(j, "ch");
    auto *psel = proc.jp(j, "sel");
    const int ch = (int)std::lround(pch->convertFrom0to1(pch->getValue()));
    const int sel = (int)std::lround(psel->convertFrom0to1(psel->getValue()));
    const bool muted = proc.jp(j, "mute")->getValue() > 0.5f;
    const bool armed = proc.apvts.getParameter("arm")->getValue() > 0.5f;
    auto a = r.reduced(7.0f, 4.0f);
    const juce::Colour on = mode == M_OFF ? col::OLED_DIM : col::OLED;
    g.setColour(on);
    g.setFont(font(25.0f, 2));
    g.drawText(modeName(mode), a.withHeight(28.0f), juce::Justification::centredLeft, false);
    juce::String chs = ch == 0 ? "ALL" : "CH " + juce::String(ch);
    g.setColour(mode == M_OFF ? col::OLED_DIM : col::OLED.withAlpha(0.85f));
    g.setFont(font(15.0f, 1));
    g.drawText(chs, a.withHeight(28.0f), juce::Justification::centredRight, false);
    bool voiceMode = mode == M_PITCH || mode == M_GATE || mode == M_TRIG || mode == M_VELO || mode == M_ENV;
    juce::String line2 = voiceMode ? juce::String(selName(sel)) : mode == M_OFF ? juce::String("-") : juce::String(mode == M_MOD ? "CONTROLLER" : "TRANSPORT");
    if (proc.calJackRunning() == j)
        line2 = "CALIBRATING";
    g.setColour(proc.calJackRunning() == j ? col::OLED_HOT : col::OLED_DIM.brighter(0.3f));
    g.setFont(font(14.0f, 1));
    g.drawText(line2, juce::Rectangle<float>(a.getX(), a.getY() + 28.0f, a.getWidth(), 18.0f), juce::Justification::centredLeft, false);
    if (muted) {
        g.setColour(col::OLED_HOT);
        g.drawText("MUTE", juce::Rectangle<float>(a.getX(), a.getY() + 28.0f, a.getWidth(), 18.0f), juce::Justification::centredRight, false);
    }
    /* the voltage now, and a bar from -10 to +10 V */
    const float v = proc.volts[(size_t)j].load();
    juce::String vs = !armed ? juce::String("SAFE  0 V") : (v >= 0.0f ? "+" : "") + juce::String(v, 3) + " V";
    g.setColour(armed ? col::OLED : col::OLED_DIM);
    g.setFont(font(19.0f, 1));
    g.drawText(vs, juce::Rectangle<float>(a.getX(), a.getY() + 46.0f, a.getWidth(), 22.0f), juce::Justification::centredLeft, false);
    auto bar = juce::Rectangle<float>(a.getX(), a.getBottom() - 4.0f, a.getWidth(), 3.0f);
    g.setColour(col::OLED_DIM.withAlpha(0.35f));
    g.fillRect(bar);
    g.setColour(col::OLED_DIM);
    g.fillRect(bar.getCentreX() - 0.5f, bar.getY() - 2.0f, 1.0f, bar.getHeight() + 4.0f);
    float t = juce::jlimit(-1.0f, 1.0f, v / 10.0f);
    g.setColour(col::OLED);
    if (t >= 0.0f)
        g.fillRect(bar.getCentreX(), bar.getY(), bar.getWidth() * 0.5f * t, bar.getHeight());
    else
        g.fillRect(bar.getCentreX() + bar.getWidth() * 0.5f * t, bar.getY(), -bar.getWidth() * 0.5f * t, bar.getHeight());
}

void Panel::paintKnobLabel(int j, int k, juce::Graphics &g, juce::Rectangle<float> r)
{
    const int mode = proc.modeOf(j);
    auto t = knobText(mode, k, proc.knobOf(j, k));
    auto a = r.reduced(5.0f, 3.0f);
    g.setColour(col::OLED_DIM.brighter(0.35f));
    g.setFont(font(13.0f, 1));
    g.drawFittedText(t.name, a.removeFromTop(15.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
    g.setColour(mode == M_OFF ? col::OLED_DIM : col::OLED);
    g.setFont(font(16.5f, 2));
    g.drawFittedText(t.value, a.toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
}

void Panel::paintSwitchLabel(int j, juce::Graphics &g, juce::Rectangle<float> r)
{
    const int mode = proc.modeOf(j);
    const bool down = proc.jp(j, "sw")->getValue() > 0.5f;
    auto a = r.reduced(5.0f, 3.0f);
    if (mode == M_OFF) {
        g.setColour(col::OLED_DIM);
        g.setFont(font(14.0f, 1));
        g.drawText("-", a, juce::Justification::centredLeft, false);
        return;
    }
    auto line = [&](const char *s, bool active, juce::Rectangle<float> rr) {
        g.setColour(active ? col::OLED : col::OLED_DIM.withAlpha(0.75f));
        g.setFont(font(active ? 15.5f : 14.0f, active ? 2 : 1));
        g.drawFittedText((active ? juce::String::fromUTF8("\xe2\x96\xb8 ") : juce::String("  ")) + pm(s), rr.toNearestInt(),
                         juce::Justification::centredLeft, 1, 0.75f);
    };
    line(switchUp(mode), !down, a.removeFromTop(a.getHeight() * 0.5f));
    line(switchDown(mode), down, a);
}

void Panel::paintSystemScreen(juce::Graphics &g, juce::Rectangle<float> r)
{
    auto a = r.reduced(8.0f, 4.0f);
    auto *pi = proc.apvts.getParameter("iface");
    const int iface = (int)std::lround(pi->convertFrom0to1(pi->getValue()));
    const float fs = proc.scaleVolts();
    juce::String kind = iface == 0 ? (proc.scaleMeasured() ? "MEASURED" : "NOT MEASURED YET") : iface == 3 ? "CUSTOM" : "SET";
    g.setColour(col::OLED_DIM.brighter(0.35f));
    g.setFont(font(13.5f, 1));
    g.drawText("INTERFACE FULL SCALE", a.withHeight(16.0f), juce::Justification::centredLeft, false);
    g.setColour(iface == 0 && !proc.scaleMeasured() ? col::OLED_HOT : col::OLED_DIM.brighter(0.35f));
    g.drawText(kind, a.withHeight(16.0f), juce::Justification::centredRight, false);
    g.setColour(col::OLED);
    g.setFont(font(26.0f, 2));
    g.drawText(pm("+-") + juce::String(fs, 2) + " V", juce::Rectangle<float>(a.getX(), a.getY() + 15.0f, a.getWidth(), 28.0f), juce::Justification::centredLeft, false);
    auto *pr = proc.apvts.getParameter("root");
    auto *pb = proc.apvts.getParameter("bend");
    int root = rootNote((int)std::lround(pr->convertFrom0to1(pr->getValue())));
    int bend = (int)std::lround(pb->convertFrom0to1(pb->getValue()));
    g.setFont(font(14.5f, 1));
    g.setColour(col::OLED.withAlpha(0.85f));
    juce::String outs = juce::String(proc.outChannels.load()) + " OF 8 JACKS ROUTED";
    g.drawText("0 V = " + juce::String(noteName(root)) + "    BEND " + pm("+-") + juce::String(bend) + " ST    " + outs,
               juce::Rectangle<float>(a.getX(), a.getBottom() - 18.0f, a.getWidth(), 18.0f), juce::Justification::centredLeft, false);
}

void Panel::paintClockScreen(juce::Graphics &g, juce::Rectangle<float> r)
{
    auto a = r.reduced(8.0f, 4.0f);
    const int src = proc.clockSource.load();
    const char *SRC[4] = {"STOPPED", "HOST", "MIDI CLOCK", "OWN CLOCK"};
    g.setColour(col::OLED_DIM.brighter(0.35f));
    g.setFont(font(13.5f, 1));
    g.drawText("CLOCK FROM", a.withHeight(16.0f), juce::Justification::centredLeft, false);
    g.setColour(src == 0 ? col::OLED_DIM : col::OLED);
    g.setFont(font(14.5f, 2));
    g.drawText(SRC[juce::jlimit(0, 3, src)], a.withHeight(16.0f), juce::Justification::centredRight, false);
    g.setColour(col::OLED);
    g.setFont(font(26.0f, 2));
    const double bpm = proc.bpmNow.load();
    g.drawText(juce::String(bpm, 1) + " BPM", juce::Rectangle<float>(a.getX(), a.getY() + 15.0f, a.getWidth(), 28.0f), juce::Justification::centredLeft, false);
    g.setFont(font(14.5f, 1));
    g.setColour(col::OLED.withAlpha(0.85f));
    juce::String l3;
    if (src != 0) {
        double ppq = juce::jmax(0.0, proc.ppqNow.load());
        long long beat = (long long)std::floor(ppq);
        l3 = "BAR " + juce::String((int)(beat / 4) + 1) + "  BEAT " + juce::String((int)(beat % 4) + 1);
    } else if (proc.midiClockSeen.load())
        l3 = "MIDI CLOCK COMING IN - WAITING FOR START";
    else
        l3 = proc.isStandalone() ? "RUN STARTS V0LT'S OWN CLOCK" : "FOLLOWS YOUR DAW (OR RUN)";
    if (proc.isStandalone() && src == 0 && proc.virtualPortOpen() && !proc.midiClockSeen.load())
        l3 = "MIDI PORT \"V0LT\" OPEN - RUN: OWN CLOCK";
    g.drawFittedText(l3, juce::Rectangle<float>(a.getX(), a.getBottom() - 18.0f, a.getWidth(), 18.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
}

void Panel::paintCalScreen(juce::Graphics &g, juce::Rectangle<float> r)
{
    auto a = r.reduced(9.0f, 5.0f);
    const int target = proc.calTarget.load();
    const int running = proc.calJackRunning();
    const int j = running >= 0 ? running : target;
    const auto t = proc.calTable(j);
    const int st = proc.calState();
    /* the head line */
    g.setColour(col::OLED);
    g.setFont(font(17.0f, 2));
    g.drawText("OUT " + juce::String(j + 1) + juce::String::fromUTF8("  \xe2\x86\x92  VCO  \xe2\x86\x92  CAL IN ") + (proc.calInput.load() ? "R" : "L"),
               a.withHeight(20.0f), juce::Justification::centredLeft, false);
    juce::String right;
    if (running >= 0) {
        int total = 0, done = proc.calProgress(total);
        right = juce::String(done) + " / " + juce::String(juce::jmax(total, done));
    } else if (t.valid)
        right = "CALIBRATED " + juce::String(t.when).substring(0, 10);
    else
        right = "NOT CALIBRATED";
    g.setColour(t.valid || running >= 0 ? col::OLED : col::OLED_DIM);
    g.setFont(font(14.0f, 1));
    g.drawText(right, a.withHeight(20.0f), juce::Justification::centredRight, false);

    /* the plot: the points measured (pitch over the digital value) while it runs; the VCO's tracking error over
     * the volts (cents, the line through the points = 0) when calibrated */
    auto plot = juce::Rectangle<float>(a.getX() + 30.0f, a.getY() + 25.0f, a.getWidth() - 34.0f, 48.0f);
    g.setColour(col::OLED_DIM.withAlpha(0.35f));
    g.drawRect(plot, 1.0f);
    g.setFont(font(12.0f, 1));
    if (running >= 0) {
        auto pts = proc.calPoints();
        if (!pts.empty()) {
            float d0 = 1e9f, d1 = -1e9f, o0 = 1e9f, o1 = -1e9f;
            for (auto &p : pts) {
                float o = std::log2(p.hz / 440.0f);
                d0 = juce::jmin(d0, p.d), d1 = juce::jmax(d1, p.d), o0 = juce::jmin(o0, o), o1 = juce::jmax(o1, o);
            }
            d0 = juce::jmin(d0, -0.1f), d1 = juce::jmax(d1, 0.1f), o0 -= 0.5f, o1 += 0.5f;
            g.setColour(col::OLED_HOT);
            for (auto &p : pts) {
                float x = plot.getX() + (p.d - d0) / (d1 - d0) * plot.getWidth();
                float y = plot.getBottom() - (std::log2(p.hz / 440.0f) - o0) / (o1 - o0) * plot.getHeight();
                g.fillEllipse(x - 3.0f, y - 3.0f, 6.0f, 6.0f);
            }
        }
        g.setColour(col::OLED_DIM.brighter(0.3f));
        g.drawText("PITCH", juce::Rectangle<float>(a.getX(), plot.getY(), 30.0f, 14.0f), juce::Justification::centredLeft, false);
    } else if (t.valid) {
        const float span = juce::jmax(5.0f, std::ceil(t.maxErr / 5.0f) * 5.0f);
        float v0 = 1e9f, v1 = -1e9f;
        for (int i = 0; i < t.n; ++i) {
            float v = t.d[i] * t.slope;
            v0 = juce::jmin(v0, v), v1 = juce::jmax(v1, v);
        }
        v0 = std::floor(v0) - 0.5f, v1 = std::ceil(v1) + 0.5f;
        g.setColour(col::OLED_DIM.withAlpha(0.6f));
        g.drawHorizontalLine((int)plot.getCentreY(), plot.getX(), plot.getRight());
        for (int v = (int)std::ceil(v0); v <= (int)std::floor(v1); ++v) {
            float x = plot.getX() + ((float)v - v0) / (v1 - v0) * plot.getWidth();
            g.setColour(col::OLED_DIM.withAlpha(v == 0 ? 0.6f : 0.25f));
            g.drawVerticalLine((int)x, plot.getY(), plot.getBottom());
            g.setColour(col::OLED_DIM.brighter(0.2f));
            g.drawText(juce::String(v) + "V", juce::Rectangle<float>(x - 14.0f, plot.getBottom() + 1.0f, 28.0f, 13.0f), juce::Justification::centred, false);
        }
        juce::Path line;
        for (int i = 0; i < t.n; ++i) {
            float v = t.d[i] * t.slope;
            float x = plot.getX() + (v - v0) / (v1 - v0) * plot.getWidth();
            float y = plot.getCentreY() - t.errCents[i] / span * plot.getHeight() * 0.5f;
            if (i == 0)
                line.startNewSubPath(x, y);
            else
                line.lineTo(x, y);
        }
        g.setColour(col::OLED.withAlpha(0.6f));
        g.strokePath(line, juce::PathStrokeType(1.3f));
        g.setColour(col::OLED);
        for (int i = 0; i < t.n; ++i) {
            float v = t.d[i] * t.slope;
            float x = plot.getX() + (v - v0) / (v1 - v0) * plot.getWidth();
            float y = plot.getCentreY() - t.errCents[i] / span * plot.getHeight() * 0.5f;
            g.fillEllipse(x - 2.6f, y - 2.6f, 5.2f, 5.2f);
        }
        g.setColour(col::OLED_DIM.brighter(0.3f));
        g.drawText(pm("+") + juce::String((int)span), juce::Rectangle<float>(a.getX(), plot.getY() - 2.0f, 28.0f, 13.0f), juce::Justification::centredLeft, false);
        g.drawText("CT", juce::Rectangle<float>(a.getX(), plot.getCentreY() - 7.0f, 28.0f, 13.0f), juce::Justification::centredLeft, false);
        g.drawText("-" + juce::String((int)span), juce::Rectangle<float>(a.getX(), plot.getBottom() - 12.0f, 28.0f, 13.0f), juce::Justification::centredLeft, false);
    } else {
        g.setColour(col::OLED_DIM.brighter(0.2f));
        g.setFont(font(14.0f, 1));
        g.drawFittedText("Patch OUT " + juce::String(j + 1) + " into a VCO's 1 V/oct input and the VCO's sound into the input chosen below, ARM, then CALIBRATE.",
                         plot.reduced(8.0f, 4.0f).toNearestInt(), juce::Justification::centred, 3, 0.9f);
    }

    /* the summary, or what is happening, or what went wrong */
    juce::String msg;
    juce::Colour mc = col::OLED;
    bool summary = false;
    if (juce::Time::getMillisecondCounter() < calNoteUntil && calNote.isNotEmpty()) {
        msg = calNote;
        mc = col::OLED_HOT;
    } else if (running >= 0 || st == V0ltProcessor::CAL_FAILED) {
        msg = proc.calMessage();
        mc = st == V0ltProcessor::CAL_FAILED ? col::OLED_HOT : col::OLED;
    } else if (t.valid) {
        const auto dot = juce::String::fromUTF8("  \xc2\xb7  ");
        msg = pm("+-") + juce::String(t.fullScale(), 2) + " V full scale" + dot + juce::String(t.n) + " points" + dot + "VCO off by up to " +
              juce::String(t.maxErr, 1) + " ct" + dot + "TUNED corrects it";
        summary = true;
    } else
        msg = "Not calibrated: this jack uses the interface's full scale (OUTPUT).";
    g.setColour(mc);
    g.setFont(font(14.0f, 1));
    /* (calibrated: one line under the volts; else two, where the plot has no scale under it) */
    auto mr = summary ? juce::Rectangle<float>(a.getX(), a.getBottom() - 17.0f, a.getWidth(), 17.0f)
                      : juce::Rectangle<float>(a.getX(), plot.getBottom() + 3.0f, a.getWidth(), a.getBottom() - plot.getBottom() - 3.0f);
    g.drawFittedText(msg, mr.toNearestInt(), juce::Justification::centredLeft, summary ? 1 : 2, 0.9f);
}

/* ======================================================================================== poll === */
void Panel::poll()
{
    const bool moving = sharp.moving || dfui::inMotion();
    if (wasMoving && !moving)
        repaint();
    wasMoving = moving;
    const auto now = juce::Time::getMillisecondCounter();
    for (int j = 0; j < NJ; ++j) {
        uint32_t a = proc.activity[(size_t)j].load();
        if (a != lastAct[j]) {
            lastAct[j] = a;
            actUntil[j] = now + 60u;
        }
        bool plugged = proc.modeOf(j) != M_OFF;
        if (jacks[(size_t)j]->plugged != plugged) {
            jacks[(size_t)j]->plugged = plugged;
            jacks[(size_t)j]->repaint();
        }
    }
    for (auto *k : knobs)
        k->update();
    for (auto *s : switches)
        s->update();
    for (auto *b : buttons)
        b->update();
    for (auto *l : leds)
        l->update();
    static int tick = 0;
    if (++tick % 2 == 0 && !moving)
        for (auto *s : screens)
            s->repaint();
}

/* ================================================================================== the picture === */
juce::Image Panel::makeBackground(juce::Rectangle<float> area, float sc)
{
    std::vector<juce::Point<float>> hot;
    for (auto *k : knobs)
        hot.push_back(k->getBounds().toFloat().getCentre());
    for (auto *b : buttons)
        hot.push_back(b->getBounds().toFloat().getCentre());
    juce::Image pic = dfui::renderRack((float)W, (float)H, sc, modules, hot, area);

    /* the print, on its own layer (so it can wear) */
    juce::Image ink(juce::Image::ARGB, pic.getWidth(), pic.getHeight(), true);
    {
        juce::Graphics g(ink);
        g.addTransform(juce::AffineTransform::translation(-area.getX(), -area.getY()).scaled(sc));
        auto ticks = [&](float cx, float cy, float r0, int n, juce::Colour c) {
            g.setColour(c);
            for (int k = 0; k < n; ++k) {
                float a = ((float)k / (float)(n - 1) * 2.0f - 1.0f) * KNOB_ARC;
                float r1 = r0 + ((k == 0 || k == n - 1 || k == n / 2) ? 3.6f : 2.2f);
                g.drawLine(cx + std::sin(a) * r0, cy - std::cos(a) * r0, cx + std::sin(a) * r1, cy - std::cos(a) * r1, 1.0f);
            }
        };
        auto bezel = [&](juce::Rectangle<float> r) {
            /* the display's window: a black frame round the glass */
            g.setColour(juce::Colour(0xff0b0c0d));
            g.fillRoundedRectangle(r.expanded(3.0f), 3.5f);
            g.setColour(juce::Colours::white.withAlpha(0.10f));
            g.drawRoundedRectangle(r.expanded(3.4f), 3.8f, 0.8f);
        };
        auto outBox = [&](float cx, float cy, float w, float h) {
            /* an output: printed solid, the legend cut out of it (Eurorack's way of telling outputs from inputs) */
            g.setColour(col::ORANGE);
            g.fillRoundedRectangle(juce::Rectangle<float>(w, h).withCentre({cx, cy}), 4.0f);
        };

        for (int j = 0; j < NJ; ++j) {
            const float x0 = stripX(j), cx = x0 + 70.0f;
            /* the number, the module's name */
            g.setColour(col::ORANGE);
            g.fillRoundedRectangle(juce::Rectangle<float>(x0 + 10.0f, TITLE_Y, 30.0f, 24.0f), 3.0f);
            text(g, juce::String(j + 1), x0 + 25.0f, TITLE_Y + 12.5f, 21.0f, juce::Colour(0xff1b1c1e), 2, 30.0f);
            textL(g, "OUT", x0 + 46.0f, TITLE_Y + 12.5f, 16.0f, col::PRINT, 2, 60.0f);
            textR(g, "MIDI", x0 + 116.0f, TITLE_Y + 12.5f, 11.0f, col::PRINT_DIM, 1, 40.0f);
            bezel({x0 + 10.0f, SCREEN_Y, STRIP_W - 20.0f, SCREEN_H});
            text(g, "MODE", x0 + 28.0f, BTN_Y - 18.0f, 11.5f, col::PRINT, 1, 40.0f);
            text(g, "CH", x0 + 70.0f, BTN_Y - 18.0f, 11.5f, col::PRINT, 1, 40.0f);
            text(g, "MUTE", x0 + 112.0f, BTN_Y - 18.0f, 11.5f, col::PRINT, 1, 40.0f);
            for (int k = 0; k < 3; ++k) {
                const float d = k == 0 ? 44.0f : 38.0f;
                ticks(x0 + 36.0f, KNOB_Y[k], d * 0.5f + 3.0f, 11, col::PRINT_DIM);
                text(g, juce::String::charToString((juce::juce_wchar)('A' + k)), x0 + 11.0f, KNOB_Y[k] - d * 0.5f - 2.0f, 13.0f, col::ORANGE, 2, 16.0f);
                bezel({x0 + 66.0f, KNOB_Y[k] - 19.0f, 66.0f, 38.0f});
            }
            bezel({x0 + 66.0f, SWITCH_Y - 21.0f, 66.0f, 42.0f});
            text(g, "LEVEL", x0 + 36.0f, LED_Y + 17.0f, 11.5f, col::PRINT, 1, 50.0f);
            text(g, "CAL", x0 + 104.0f, LED_Y + 17.0f, 11.5f, col::PRINT, 1, 40.0f);
            /* the output: its box, the legend reversed out of it */
            outBox(cx, JACK_Y - 9.0f, 60.0f, 70.0f);
            text(g, "OUT " + juce::String(j + 1), cx, JACK_Y - 33.0f, 12.5f, juce::Colour(0xff1b1c1e), 2, 60.0f);
        }

        /* SYSTEM */
        const float X = SYS_X;
        {
            /* the name: its 0 a zero, slashed (V-zero-LT, not VOLT) */
            juce::GlyphArrangement ga;
            ga.addLineOfText(font(48.0f, 2), "V0LT", X + 16.0f, 68.0f);
            g.setColour(col::PRINT);
            ga.draw(g);
            auto z = ga.getBoundingBox(1, 1, true);
            g.drawLine(z.getX() + z.getWidth() * 0.2f, z.getBottom() - z.getHeight() * 0.22f, z.getRight() - z.getWidth() * 0.2f,
                       z.getY() + z.getHeight() * 0.22f, 3.0f);
        }
        textL(g, "CV  " + juce::String::fromUTF8("\xc2\xb7") + "  GATE  " + juce::String::fromUTF8("\xc2\xb7") + "  CLOCK  " +
                     juce::String::fromUTF8("\xc2\xb7") + "  CALIBRATED",
              X + 124.0f, 44.0f, 14.0f, col::PRINT, 1, 280.0f);
        textL(g, "THE EURORACK BRIDGE FOR DC-COUPLED INTERFACES", X + 124.0f, 62.0f, 11.5f, col::PRINT_DIM, 1, 290.0f);
        g.setColour(col::ORANGE);
        g.fillRect(X + 16.0f, 80.0f, SYS_W - 32.0f, 2.0f);
        auto section = [&](const char *name, float top, float bot) {
            g.setColour(col::ORANGE);
            g.setFont(font(15.0f, 2));
            float w = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), name) + 12.0f;
            g.drawText(name, juce::Rectangle<float>(X + 16.0f, top - 9.0f, w, 18.0f), juce::Justification::centredLeft, false);
            g.setColour(col::PRINT_DIM.withAlpha(0.6f));
            g.drawLine(X + 16.0f + w, top, X + SYS_W - 16.0f, top, 0.9f);
            g.drawLine(X + 16.0f, bot, X + SYS_W - 16.0f, bot, 0.9f);
        };
        section("OUTPUT", OUT_TOP, OUT_BOT);
        section("CLOCK", CLK_TOP, CLK_BOT);
        section("CALIBRATE", CAL_TOP, CAL_BOT);

        /* OUTPUT: ARM (SAFE above, ARMED below), LIVE */
        text(g, "SAFE", X + 46.0f, OUT_TOP + 22.0f, 12.5f, col::PRINT, 2, 60.0f);
        text(g, "ARMED", X + 46.0f, OUT_TOP + 103.0f, 12.5f, col::ORANGE, 2, 60.0f);
        text(g, "LIVE", X + 46.0f, OUT_TOP + 146.0f, 11.5f, col::PRINT, 1, 50.0f);
        bezel({X + 100.0f, OUT_TOP + 22.0f, SYS_W - 114.0f, 70.0f});
        const float rowY = OUT_TOP + 146.0f;
        text(g, "SCALE", X + 128.0f, rowY - 24.0f, 11.5f, col::PRINT, 1, 50.0f);
        text(g, "CUSTOM V", X + 200.0f, rowY - 31.0f, 11.5f, col::PRINT, 1, 70.0f);
        ticks(X + 200.0f, rowY, 20.0f, 11, col::PRINT_DIM);
        text(g, "0 V NOTE", X + 282.0f, rowY - 44.0f, 11.5f, col::PRINT, 1, 70.0f);
        for (int i = 0; i < NROOT; ++i) {
            float a = ((float)i / (float)(NROOT - 1) * 2.0f - 1.0f) * KNOB_ARC;
            text(g, noteName(rootNote(i)), X + 282.0f + std::sin(a) * 27.0f, rowY + 1.0f - std::cos(a) * 26.0f, 10.5f, col::PRINT_DIM, 1, 24.0f);
        }
        text(g, "BEND", X + 364.0f, rowY - 31.0f, 11.5f, col::PRINT, 1, 50.0f);
        ticks(X + 364.0f, rowY, 20.0f, 5, col::PRINT_DIM);
        text(g, "0", X + 364.0f - 25.0f, rowY + 17.0f, 10.5f, col::PRINT_DIM, 1, 16.0f);
        text(g, "24", X + 364.0f + 25.0f, rowY + 17.0f, 10.5f, col::PRINT_DIM, 1, 16.0f);

        /* CLOCK */
        bezel({X + 14.0f, CLK_TOP + 24.0f, 236.0f, 80.0f});
        text(g, "RUN", X + 290.0f, CLK_TOP + 31.0f, 11.5f, col::PRINT, 1, 40.0f);
        text(g, "BEAT", X + 290.0f, CLK_TOP + 117.0f, 11.5f, col::PRINT, 1, 40.0f);
        text(g, "TEMPO", X + 364.0f, CLK_TOP + 30.0f, 11.5f, col::PRINT, 1, 60.0f);
        textL(g, "OWN CLOCK", X + 336.0f, CLK_TOP + 120.0f, 10.5f, col::PRINT_DIM, 1, 80.0f);

        /* CALIBRATE */
        bezel({X + 14.0f, CAL_TOP + 24.0f, SYS_W - 28.0f, CAL_SCREEN_H});
        const float cy = CAL_ROW;
        text(g, "JACK", X + 48.0f, cy - 42.0f, 11.5f, col::PRINT, 1, 50.0f);
        for (int i = 0; i < NJ; ++i) {
            float a = ((float)i / (float)(NJ - 1) * 2.0f - 1.0f) * KNOB_ARC;
            text(g, juce::String(i + 1), X + 48.0f + std::sin(a) * 29.0f, cy + 1.0f - std::cos(a) * 28.0f, 10.5f, col::PRINT_DIM, 1, 16.0f);
        }
        text(g, "IN L", X + 128.0f, cy - 36.0f, 11.5f, col::PRINT, 2, 40.0f);
        text(g, "IN R", X + 128.0f, cy + 37.0f, 11.5f, col::PRINT, 2, 40.0f);
        text(g, "SIGNAL", X + 184.0f, cy + 17.0f, 11.5f, col::PRINT, 1, 50.0f);
        text(g, "CALIBRATE", X + 262.0f, cy - 26.0f, 12.0f, col::ORANGE, 2, 80.0f);
        text(g, "CLEAR", X + 352.0f, cy - 24.0f, 11.5f, col::PRINT, 1, 50.0f);

        /* the maker */
        textR(g, "SWTDR34MZ", X + SYS_W - 24.0f, (float)H - 24.0f, 13.0f, col::PRINT_DIM, 2, 120.0f);
        textL(g, "SWTD AUDIO", X + 24.0f, (float)H - 24.0f, 11.5f, col::PRINT_DIM, 1, 120.0f);
    }
    {
        /* the print worn thin here and there (never gone) */
        juce::Image::BitmapData bd(ink, juce::Image::BitmapData::readWrite);
        for (int y = 0; y < ink.getHeight(); ++y)
            for (int x = 0; x < ink.getWidth(); ++x) {
                auto c = bd.getPixelColour(x, y);
                if (c.getAlpha() == 0)
                    continue;
                float ux = area.getX() + (float)x / sc, uy = area.getY() + (float)y / sc;
                float n = 0.5f + 0.5f * std::sin(ux * 0.11f + std::sin(uy * 0.07f) * 3.0f) * std::sin(uy * 0.13f + ux * 0.02f);
                int px = (int)(ux * 2.0f), py = (int)(uy * 2.0f);
                float speck = (float)((juce::uint32)((juce::uint32)px * 73856093u ^ (juce::uint32)py * 19349663u) % 1000u) / 1000.0f;
                float keep = 0.88f + 0.12f * n - (speck > 0.996f ? 0.35f : 0.0f);
                bd.setPixelColour(x, y, c.withMultipliedAlpha(juce::jlimit(0.3f, 1.0f, keep)));
            }
    }
    juce::Graphics g(pic);
    g.drawImageAt(ink, 0, 0);
    g.addTransform(juce::AffineTransform::translation(-area.getX(), -area.getY()).scaled(sc));
    /* a little grime round the feet of the knobs and buttons; light smudges of skin grease on the panel between the
     * parts (dark anodizing shows it lighter); scratches; dust */
    uint32_t ds = 555u;
    auto rnd = [&ds]() {
        ds = ds * 1664525u + 1013904223u;
        return (float)((ds >> 8) & 0xffff) / 65535.0f;
    };
    for (auto *k : knobs) {
        auto c = k->getBounds().toFloat().getCentre();
        float rad = k->d * 0.5f;
        juce::ColourGradient cg(juce::Colour(0x00000000), c.x, c.y, juce::Colour(0x00000000), c.x + rad + 7.0f, c.y, true);
        cg.addColour(rad / (rad + 7.0f), juce::Colour::fromFloatRGBA(0.0f, 0.0f, 0.0f, 0.0f));
        cg.addColour((rad + 1.2f) / (rad + 7.0f), juce::Colour::fromFloatRGBA(0.0f, 0.0f, 0.0f, 0.22f + 0.1f * rnd()));
        g.setGradientFill(cg);
        g.fillEllipse(juce::Rectangle<float>((rad + 7.0f) * 2.0f, (rad + 7.0f) * 2.0f).withCentre(c.translated(rnd() - 0.5f, rnd() - 0.5f)));
    }
    /* the smudges: only on free panel, away from every part */
    auto freeAt = [&](juce::Point<float> p, float r) {
        for (auto &c : parts)
            if (c->getBounds().toFloat().expanded(r).contains(p))
                return false;
        for (auto &m : modules)
            if (m.r.reduced(r).contains(p))
                return true;
        return false;
    };
    int placed = 0;
    for (int tries = 0; tries < 400 && placed < 26; ++tries) {
        juce::Point<float> p(rnd() * (float)W, 30.0f + rnd() * ((float)H - 60.0f));
        float rr = 6.0f + 9.0f * rnd();
        if (!freeAt(p, rr))
            continue;
        ++placed;
        juce::ColourGradient cg(juce::Colours::white.withAlpha(0.035f + 0.03f * rnd()), p.x, p.y, juce::Colours::white.withAlpha(0.0f), p.x + rr, p.y, true);
        g.setGradientFill(cg);
        g.fillEllipse(juce::Rectangle<float>(rr * 2.0f, rr * 1.6f).withCentre(p));
    }
    for (auto &m : modules) {
        dfui::drawScratches(g, m.r.reduced(6.0f), (int)(m.r.getWidth() * 0.06f), m.seed + 9u, false);
        /* dust on dark metal: fine grey specks, few of them bright */
        uint32_t dsd = m.seed * 2654435761u + 7u;
        auto dr = [&dsd]() {
            dsd ^= dsd << 13;
            dsd ^= dsd >> 17;
            dsd ^= dsd << 5;
            return (float)(dsd & 0xffffff) / 16777216.0f;
        };
        const int nd = (int)(m.r.getWidth() * 0.7f);
        for (int i = 0; i < nd; ++i) {
            juce::Point<float> p(m.r.getX() + 2.0f + dr() * (m.r.getWidth() - 4.0f), m.r.getY() + 2.0f + dr() * (m.r.getHeight() - 4.0f));
            float sz = juce::jmax(0.5f / sc, 0.15f + 0.4f * dr() * dr());
            float tone = 0.3f + 0.25f * dr();
            g.setColour(juce::Colour::fromFloatRGBA(tone, tone * 0.98f, tone * 0.95f, 0.18f + 0.35f * dr()));
            g.fillEllipse(juce::Rectangle<float>(sz * 2.0f, sz * 2.0f).withCentre(p));
        }
    }
    return pic;
}

void Panel::paint(juce::Graphics &g)
{
    const float density = physScale(g);
    if (sharp.moving || (lastDensity > 0.0f && std::fabs(density - lastDensity) > 0.001f))
        dfui::markMotion();
    lastDensity = density;
    const float full = dfui::bucket(juce::jlimit(0.5f, 3.0f, sharp.full(density)));
    if (bg.isNull() || (!dfui::inMotion() && std::fabs(full - bgScale) > 0.01f)) {
        bgScale = full;
        bg = makeBackground({0.0f, 0.0f, (float)W, (float)H}, full);
    }
    g.drawImage(bg, getLocalBounds().toFloat());
    sharp.draw(g, density, bgScale, [this](juce::Graphics &zg, float zd) {
        auto part = sharp.r.expanded(4.0f).getIntersection({0.0f, 0.0f, (float)W, (float)H});
        auto img = makeBackground(part, juce::jmin(zd, 6.0f));
        zg.drawImage(img, part);
    }, dfui::inMotion());
}

std::vector<szoom::Section> Panel::zoomSections() const
{
    std::vector<szoom::Section> v;
    for (int j = 0; j < NJ; ++j) {
        const float x0 = stripX(j);
        auto area = juce::Rectangle<float>(x0, MOD_Y + 20.0f, STRIP_W, JACK_Y + 40.0f - MOD_Y - 20.0f);
        auto tab = juce::Rectangle<float>(x0 + 8.0f, TITLE_Y - 2.0f, 78.0f, 28.0f);
        v.push_back({area, tab});
    }
    auto sec = [&](const char *name, float top, float bot) {
        auto area = juce::Rectangle<float>(SYS_X + 6.0f, top - 12.0f, SYS_W - 12.0f, bot - top + 18.0f);
        auto tab = szoom::tabFor(name, font(15.0f, 2), SYS_X + 16.0f, top - 9.0f, 18.0f);
        v.push_back({area, tab});
    };
    sec("OUTPUT", OUT_TOP, OUT_BOT);
    sec("CLOCK", CLK_TOP, CLK_BOT);
    sec("CALIBRATE", CAL_TOP, CAL_BOT);
    return v;
}
} // namespace vui
