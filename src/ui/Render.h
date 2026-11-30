/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (HEXENKESSEL, V0LT) */
/* The panel's parts rendered pixel by pixel, as light falls on their materials: a broad key light from the upper left,
 * and a lamp off to the upper right whose reflection only shows here and there (on the satin paint where it is
 * smooth enough, on the glossy display, on the rubber). The case's off-white paint (a fine orange-peel, a little
 * grime in its corners and where hands go), white heptagonal plastic knobs, black knurled encoders, rubber buttons
 * (lit through), backlit pads. And what years of use leave: fingerprints in the paint and on the glass, dust, fine
 * scratches, no two knobs quite alike. Every imperfection comes from a seed: the same each time the panel opens. */
#pragma once
#include <juce_graphics/juce_graphics.h>
#include <functional>
#include <memory>
#include <vector>

namespace dfui
{
/* ---- speed: a picture is made at the screen's density rounded up to a few steps; while the window is being
 * resized or zoomed the pictures made are only stretched, and made anew (sharp) once it rests; and every picture's
 * rows are shared out over all the computer's cores. */
float bucket(float density);
void markMotion();                 /* (the panel's density changed: the window is moving) */
bool inMotion();                   /* (it changed less than a moment ago) */
/* whether a picture made at density `made` is to be made again for this one (never while it moves) */
inline bool stale(const juce::Image &img, float made, float density)
{
    return img.isNull() || (!inMotion() && std::abs(bucket(density) - made) > 0.01f);
}
/* the density to make it at now: while it moves, the one it has (a change of its look only, not of size) */
inline float madeAt(const juce::Image &img, float made, float density)
{
    return img.isNull() || !inMotion() ? bucket(density) : made;
}
/* the helper threads: held by each open panel through a juce::SharedResourcePointer (they end with the last);
 * with none held, rows are made one by one */
class Workers
{
public:
    Workers();
    ~Workers();
    struct Pool;

private:
    std::unique_ptr<Pool> pool;
};
void parallelRows(int rows, const std::function<void(int)> &row);

float jitter(uint32_t seed, int k);
float shadowMargin(float d);
/* grease on the light paint: a faint darker haze, its sheen where the lamp catches it */
void addFingerprints(juce::Image &img, float sc, const std::vector<juce::Point<float>> &where, uint32_t seed, juce::Point<float> origin = {});
void drawScratches(juce::Graphics &, juce::Rectangle<float> area, int n, uint32_t seed, bool onLight);
void drawDust(juce::Graphics &, juce::Rectangle<float> area, int n, uint32_t seed, float sc);
/* the glass of the display: the lamp's reflection, a smudge */
juce::Image renderGlass(float w, float h, float sc, uint32_t seed);

/* A knob at its angle (radians, 0 = up): the image is (d + 2 * shadowMargin(d)) units square, its centre the knob's */
enum KnobStyle { KS_WHITE, KS_BLACK_POINTER, KS_ENCODER, KS_WHITE_ROUND };
juce::Image renderKnob(float d, KnobStyle style, uint32_t seed, float sc, float angle);
/* a rectangular rubber button (w x h units, its margin around it: shadowMargin(h)); lit: its colour through it */
juce::Image renderRectButton(float w, float h, uint32_t seed, float sc, juce::Colour lit, float litAmount, bool dark);
/* a round rubber button (d units), ring: a printed ring around it (transparent: none) */
juce::Image renderRoundButton(float d, uint32_t seed, float sc, juce::Colour ring, juce::Colour lit, float litAmount, bool dark);
/* a toggle switch, traced (40 x 54 units, its centre the switch's): position of positions (0 the lever up), one of
 * three variants (the nut turned, the lever a hair off), the panel's colour under it (its reflection) */
juce::Image renderToggle(float sc, int position, int positions, int variant, juce::Colour panelUnder);
/* a mechanical key's cap (w x h units; its margin: shadowMargin(h)): black or light grey plastic, dished */
juce::Image renderKey(float w, float h, uint32_t seed, float sc, bool dark, float pressed);
/* a pad: black rubber over a white backlight, glow 0..1 (lit while it plays) */
juce::Image renderPad(float w, float h, uint32_t seed, float sc, float glow);

/* ---- V0LT: the rack (a Eurorack case: its ends, the rails, the modules on them) */
constexpr float RACK_CHEEK = 14.0f;   /* the case's ends, in panel units */
constexpr float RACK_RAIL = 30.0f;    /* the rails' height, top and bottom */
struct RackModule {
    juce::Rectangle<float> r;
    juce::Colour tint;                /* its anodizing */
    uint32_t seed;
};
juce::Image renderRack(float w, float h, float sc, const std::vector<RackModule> &mods, const std::vector<juce::Point<float>> &hot,
                       juce::Rectangle<float> area = {});
/* a mounting screw (d units across, its washer), its picture's margin: shadowMargin(d) / 2 */
juce::Image renderScrew(float d, uint32_t seed, float sc);
/* a 3.5 mm jack: the picture JACK_W x JACK_H units, the jack's centre at (JACK_W / 2, JACK_CY); plugged: a cable's
 * plug in it (its colour), the cable hanging down out of the picture */
constexpr float JACK_W = 50.0f, JACK_H = 150.0f, JACK_CY = 20.0f;
juce::Image renderJack(float sc, bool plugged, juce::Colour plug, uint32_t seed);
/* a 3 mm LED (d units), the picture 3.2 d square around it: lit at level 0..1 */
juce::Image renderLed(float d, juce::Colour c, float level, float sc);
} // namespace dfui
