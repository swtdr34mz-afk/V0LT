/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (HEXENKESSEL, V0LT) */
#include "Render.h"
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>
#include "../SwtdPicture.h"

namespace dfui
{
/* ======================================================================================= speed === */
float bucket(float density)
{
    static constexpr float STEPS[] = {0.5f, 0.75f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f};
    for (float s : STEPS)
        if (density <= s * 1.001f)
            return s;
    return density;
}

namespace
{
std::atomic<juce::uint32> lastMotion{0};
}
void markMotion() { lastMotion.store(juce::jmax((juce::uint32)1, juce::Time::getMillisecondCounter())); }
bool inMotion()
{
    const auto t = lastMotion.load();
    return t != 0 && juce::Time::getMillisecondCounter() - t < 280u;
}

struct Workers::Pool {
    std::mutex m, callLock;
    std::condition_variable wake, done;
    std::vector<std::thread> threads;
    const std::function<void(int)> *job = nullptr;
    int rows = 0, active = 0;
    std::atomic<int> next{0};
    juce::uint64 gen = 0;
    bool quit = false;

    void run(const std::function<void(int)> &fn, int n)
    {
        for (int y; (y = next.fetch_add(1)) < n;)
            fn(y);
    }
    void loop()
    {
        juce::uint64 seen = 0;
        for (;;) {
            std::unique_lock<std::mutex> l(m);
            wake.wait(l, [&] { return quit || gen != seen; });
            if (quit)
                return;
            seen = gen;
            if (job == nullptr)
                continue;
            auto *fn = job;
            const int n = rows;
            ++active;
            l.unlock();
            run(*fn, n);
            l.lock();
            if (--active == 0)
                done.notify_all();
        }
    }
    void parallel(int n, const std::function<void(int)> &fn)
    {
        std::lock_guard<std::mutex> c(callLock);
        {
            std::lock_guard<std::mutex> l(m);
            job = &fn;
            rows = n;
            next.store(0);
            ++gen;
        }
        wake.notify_all();
        run(fn, n);
        std::unique_lock<std::mutex> l(m);
        done.wait(l, [&] { return active == 0; });
        job = nullptr;   /* (a helper waking late finds nothing to do) */
    }
};

namespace
{
std::atomic<Workers::Pool *> livePool{nullptr};
}

Workers::Workers()
{
    /* (held through a juce::SharedResourcePointer: the first panel opened starts them, any more share them) */
    pool = std::make_unique<Pool>();
    const int n = juce::jlimit(0, 31, (int)std::thread::hardware_concurrency() - 1);
    for (int i = 0; i < n; ++i)
        pool->threads.emplace_back([p = pool.get()] { p->loop(); });
    livePool.store(pool.get());
}
Workers::~Workers()
{
    /* (the last panel closes: all of them stopped and waited for, here and now - never left running
     * until the plugin's library is unloaded, where a host waits on them for ever) */
    livePool.store(nullptr);
    std::lock_guard<std::mutex> c(pool->callLock);
    {
        std::lock_guard<std::mutex> l(pool->m);
        pool->quit = true;
    }
    pool->wake.notify_all();
    for (auto &t : pool->threads)
        t.join();
}

void parallelRows(int rows, const std::function<void(int)> &row)
{
    auto *p = livePool.load();
    if (p == nullptr || p->threads.empty() || rows < 8) {
        for (int y = 0; y < rows; ++y)
            row(y);
        return;
    }
    p->parallel(rows, row);
}

namespace
{
struct V3 {
    float x, y, z;
};
inline V3 norm3(V3 v)
{
    float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return l > 0.0f ? V3{v.x / l, v.y / l, v.z / l} : V3{0, 0, 1};
}
inline float dot3(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float clamp01(float x) { return x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x; }
inline float smooth(float a, float b, float x)
{
    float t = clamp01((x - a) / (b - a));
    return t * t * (3.0f - 2.0f * t);
}
const V3 L = norm3({-0.55f, -0.75f, 0.95f});          /* the key light, from the upper left */
const V3 H = norm3({L.x, L.y, L.z + 1.0f});           /* (halfway to the eye, straight above) */
const V3 LAMP = norm3({0.62f, -0.5f, 0.75f});         /* the lamp, upper right */
const V3 HL = norm3({LAMP.x, LAMP.y, LAMP.z + 1.0f});

inline uint32_t hash(int x, int y, uint32_t s)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
inline float h01(int x, int y, uint32_t s) { return (float)(hash(x, y, s) & 0xffffff) / 16777216.0f; }
float vnoise(float x, float y, uint32_t s)
{
    int xi = (int)std::floor(x), yi = (int)std::floor(y);
    float fx = x - (float)xi, fy = y - (float)yi;
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    float a = h01(xi, yi, s), b = h01(xi + 1, yi, s), c = h01(xi, yi + 1, s), d = h01(xi + 1, yi + 1, s);
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}
float fbm(float x, float y, uint32_t s, int oct = 4)
{
    float v = 0.0f, a = 0.5f, f = 1.0f;
    for (int i = 0; i < oct; i++) {
        v += a * vnoise(x * f, y * f, s + (uint32_t)i * 101u);
        f *= 2.03f;
        a *= 0.5f;
    }
    return v;
}
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed : 1u) {}
    float next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return (float)(s & 0xffffff) / 16777216.0f;
    }
    float range(float a, float b) { return a + (b - a) * next(); }
};
inline void put(juce::Image::BitmapData &bd, int x, int y, float r, float g, float b, float a)
{
    bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(clamp01(r), clamp01(g), clamp01(b), clamp01(a)));
}
inline float dropShadow(float dx, float dy, float ox, float oy, float spread, float strength)
{
    float sx = dx - ox, sy = dy - oy, sr = std::sqrt(sx * sx + sy * sy);
    float t = clamp01(1.0f - (sr - 0.85f) / spread);
    return strength * t * t;
}
/* the soft shadow of a rounded rectangle (half sizes hw, hh, in its own units), offset */
inline float boxShadow(float px, float py, float hw, float hh, float rad, float ox, float oy, float spread, float strength)
{
    float qx = std::fabs(px - ox) - (hw - rad), qy = std::fabs(py - oy) - (hh - rad);
    float d = std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) + std::max(qy, 0.0f) * std::max(qy, 0.0f)) - rad;
    float t = clamp01(1.0f - d / spread);
    return strength * t * t;
}
/* a rounded rectangle's signed distance (negative inside) */
inline float boxDist(float px, float py, float hw, float hh, float rad)
{
    float qx = std::fabs(px) - (hw - rad), qy = std::fabs(py) - (hh - rad);
    float o = std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) + std::max(qy, 0.0f) * std::max(qy, 0.0f));
    return o + std::min(std::max(qx, qy), 0.0f) - rad;
}
/* a fingerprint's grease at (u, v) in its own frame (-1..1): its ridges in whorls, smeared, faded to its edge */
float printAt(float u, float v, uint32_t seed, float ridges)
{
    float r = std::sqrt(u * u + v * v * 0.75f);
    if (r >= 1.0f)
        return 0.0f;
    float wu = u + 0.35f * (fbm(u * 1.3f + 7.0f, v * 1.3f, seed, 3) - 0.5f);
    float wv = v + 0.35f * (fbm(u * 1.3f, v * 1.3f + 4.0f, seed + 5u, 3) - 0.5f);
    float cu = wu * 1.25f, cv = (wv + 0.35f) * 0.85f;
    float loop = std::sqrt(cu * cu + cv * cv) + 0.22f * cv * std::fabs(cu) - 0.12f * cu;
    float ridge = 0.5f + 0.5f * std::sin(loop * ridges * 6.2832f);
    float press = smooth(0.35f, 0.75f, fbm(u * 2.2f + 1.0f, v * 2.2f, seed + 9u, 3));
    float edge = 1.0f - smooth(0.4f, 1.0f, r);
    float smear = smooth(0.2f, 0.75f, fbm(u * 0.9f + 3.0f, v * 3.5f, seed + 13u, 3));
    return edge * (0.45f * smear + 0.55f * press * ridge) * (0.5f + 0.5f * smear);
}
struct WearGrid {
    int gw = 0, gh = 0;
    float cell = 4.0f;
    std::vector<float> v;
    WearGrid(float w, float h, const std::vector<juce::Point<float>> &hot, float rx, float ry)
    {
        gw = (int)(w / cell) + 2;
        gh = (int)(h / cell) + 2;
        v.assign((size_t)(gw * gh), 0.0f);
        for (auto &p : hot) {
            int x0 = juce::jmax(0, (int)((p.x - rx) / cell)), x1 = juce::jmin(gw - 1, (int)((p.x + rx) / cell) + 1);
            int y0 = juce::jmax(0, (int)((p.y - ry) / cell)), y1 = juce::jmin(gh - 1, (int)((p.y + ry) / cell) + 1);
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++) {
                    float dx = ((float)x * cell - p.x) / rx, dy = ((float)y * cell - p.y) / ry, q = dx * dx + dy * dy;
                    if (q < 1.0f) {
                        float &t = v[(size_t)(y * gw + x)];
                        t = juce::jmax(t, (1.0f - q) * (1.0f - q));
                    }
                }
        }
    }
    float at(float x, float y) const
    {
        float fx = x / cell, fy = y / cell;
        int xi = juce::jlimit(0, gw - 2, (int)fx), yi = juce::jlimit(0, gh - 2, (int)fy);
        float tx = clamp01(fx - (float)xi), ty = clamp01(fy - (float)yi);
        const float *r0 = &v[(size_t)(yi * gw + xi)], *r1 = r0 + gw;
        return (r0[0] * (1 - tx) + r0[1] * tx) * (1 - ty) + (r1[0] * (1 - tx) + r1[1] * tx) * ty;
    }
};
} // namespace

float jitter(uint32_t seed, int k) { return h01(k, 77, seed) * 2.0f - 1.0f; }
float shadowMargin(float d) { return d * 0.32f + 4.0f; }

void addFingerprints(juce::Image &img, float sc, const std::vector<juce::Point<float>> &where, uint32_t seed, juce::Point<float> origin)
{
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::readWrite);
    Rng rnd(seed);
    const float W = (float)img.getWidth() / sc, Hh = (float)img.getHeight() / sc;
    for (auto &pg : where) {
        const juce::Point<float> p = pg - origin;
        float a = rnd.range(-0.9f, 0.9f), sw = rnd.range(14.0f, 19.0f), sh = sw * rnd.range(1.15f, 1.4f);
        float strength = rnd.range(0.5f, 1.0f);
        uint32_t ps = (uint32_t)(rnd.next() * 100000.0f);
        int x0 = juce::jmax(0, (int)((p.x - sh) * sc)), x1 = juce::jmin(img.getWidth() - 1, (int)((p.x + sh) * sc));
        int y0 = juce::jmax(0, (int)((p.y - sh) * sc)), y1 = juce::jmin(img.getHeight() - 1, (int)((p.y + sh) * sc));
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                float ux = (float)x / sc - p.x, uy = (float)y / sc - p.y;
                float u = (ux * std::cos(a) + uy * std::sin(a)) / (sw * 0.5f), v = (-ux * std::sin(a) + uy * std::cos(a)) / (sh * 0.5f);
                float f = printAt(u, v, ps, sw / 1.0f) * strength;
                if (f <= 0.0f)
                    continue;
                auto c = bd.getPixelColour(x, y);
                /* on matte off-white: a faint grey of the skin's grease, and a sheen where the lamp falls on it */
                float lx = ((float)x / sc - 0.8f * W) / (0.35f * W), ly = ((float)y / sc - 0.14f * Hh) / (0.3f * Hh);
                float lamp = std::exp(-(lx * lx + ly * ly) * 1.3f);
                float dark = 0.045f * f, shine = 0.05f * f * lamp;
                float r = c.getFloatRed() - dark + shine, g = c.getFloatGreen() - dark * 1.02f + shine,
                      b = c.getFloatBlue() - dark * 1.1f + shine;
                bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(clamp01(r), clamp01(g), clamp01(b), 1.0f));
            }
    }
}

void drawScratches(juce::Graphics &g, juce::Rectangle<float> area, int n, uint32_t seed, bool onLight)
{
    Rng rnd(seed);
    for (int i = 0; i < n; i++) {
        float x = rnd.range(area.getX(), area.getRight()), y = rnd.range(area.getY(), area.getBottom());
        float a = rnd.range(-0.5f, 0.5f) + (rnd.next() < 0.3f ? 1.57f : 0.0f);
        float l = rnd.range(5.0f, 40.0f);
        juce::Path p;
        p.startNewSubPath(x, y);
        float bend = rnd.range(-0.05f, 0.05f);
        for (int k = 1; k <= 6; k++) {
            float t = (float)k / 6.0f, aa = a + bend * t * 6.0f;
            p.lineTo(x + std::cos(aa) * l * t, y + std::sin(aa) * l * t);
        }
        if (onLight) {
            /* on the paint: a grey groove, dirt in it, its lit lip */
            g.setColour(juce::Colour::fromFloatRGBA(0.35f, 0.34f, 0.32f, rnd.range(0.06f, 0.16f)));
            g.strokePath(p, juce::PathStrokeType(rnd.range(0.3f, 0.6f)));
            g.setColour(juce::Colours::white.withAlpha(0.18f));
            g.strokePath(p, juce::PathStrokeType(0.25f), juce::AffineTransform::translation(-0.35f, -0.35f));
        } else {
            g.setColour(juce::Colours::white.withAlpha(rnd.range(0.025f, 0.09f)));
            g.strokePath(p, juce::PathStrokeType(rnd.range(0.35f, 0.8f)));
        }
    }
}

void drawDust(juce::Graphics &g, juce::Rectangle<float> area, int n, uint32_t seed, float sc)
{
    Rng rnd(seed);
    const float px = 1.0f / sc;
    for (int i = 0; i < n; i++) {
        float x = rnd.range(area.getX(), area.getRight()), y = rnd.range(area.getY(), area.getBottom());
        float s = juce::jmax(px * 0.6f, rnd.range(0.2f, 0.8f) * (rnd.next() < 0.1f ? 1.8f : 1.0f));
        float a = rnd.range(0.3f, 0.85f);
        /* dust on a light panel: grey specks (and a few darker grains), each its tiny shadow */
        g.setColour(juce::Colours::black.withAlpha(0.12f * a));
        g.fillEllipse(x - s + s * 0.5f, y - s + s * 0.7f, 2 * s, 2 * s);
        float tone = rnd.next() < 0.2f ? rnd.range(0.2f, 0.35f) : rnd.range(0.48f, 0.62f);
        g.setColour(juce::Colour::fromFloatRGBA(tone, tone * 0.97f, tone * 0.93f, a));
        g.fillEllipse(x - s, y - s, 2 * s, 2 * s);
    }
    for (int i = 0; i < n / 50 + 1; i++) {
        float x = rnd.range(area.getX(), area.getRight()), y = rnd.range(area.getY(), area.getBottom());
        juce::Path p;
        p.startNewSubPath(x, y);
        float a = rnd.range(0.0f, 6.28f), l = rnd.range(3.0f, 10.0f);
        p.cubicTo(x + std::cos(a) * l * 0.4f + rnd.range(-2.0f, 2.0f), y + std::sin(a) * l * 0.4f + rnd.range(-2.0f, 2.0f),
                  x + std::cos(a) * l * 0.7f + rnd.range(-2.0f, 2.0f), y + std::sin(a) * l * 0.7f + rnd.range(-2.0f, 2.0f),
                  x + std::cos(a) * l, y + std::sin(a) * l);
        g.setColour(juce::Colour::fromFloatRGBA(0.4f, 0.39f, 0.37f, rnd.range(0.15f, 0.3f)));
        g.strokePath(p, juce::PathStrokeType(rnd.range(0.2f, 0.35f)));
    }
}

juce::Image renderGlass(float w, float h, float sc, uint32_t seed)
{
    const int W = juce::jmax(2, (int)std::ceil(w * sc)), Hh = juce::jmax(2, (int)std::ceil(h * sc));
    juce::Image img = swtd::picture(juce::Image::ARGB, W, Hh, true);
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    Rng rnd(seed);
    const float cx = rnd.range(0.55f, 0.75f) * w, cy = rnd.range(0.45f, 0.7f) * h, a = rnd.range(-0.6f, 0.6f);
    parallelRows(Hh, [&](int y) {
        for (int x = 0; x < W; x++) {
            float ux = (float)x / sc, uy = (float)y / sc;
            /* the lamp in the glass: a soft diagonal band at the upper right, faint */
            float band = std::exp(-std::pow(((ux / w) * 0.9f - (uy / h) * 0.35f - 0.78f) * 6.0f, 2.0f)) * (1.0f - uy / h * 0.6f);
            float u = ((ux - cx) * std::cos(a) + (uy - cy) * std::sin(a)) / 9.0f, v = (-(ux - cx) * std::sin(a) + (uy - cy) * std::cos(a)) / 12.0f;
            float f = printAt(u, v, seed, 14.0f);
            float wipe = 0.35f * smooth(0.55f, 0.8f, fbm(ux * 0.05f, uy * 0.4f, seed + 4u, 3));
            float al = juce::jmax(band * 0.085f, juce::jmax(f * 0.13f, wipe * 0.045f));
            if (al > 0.002f)
                put(bd, x, y, 0.86f, 0.89f, 0.95f, al);
        }
    });
    return img;
}

/* ==================================================================================== the knobs === */
/* A knob seen from above, lit by the key light and the lamp. Each one its own: a little off centre, its cap tilted a
 * hair, its plastic a shade older or newer, and its own years of use (wear 0..1): the grip polished smooth where
 * fingers hold it, the pointer's paint rubbed thin, grime in the grooves and where cap meets collar, a nick or two on
 * its edges, fine arcs scratched by turning, dust. Everything on it turns with it but the light. */
juce::Image renderKnob(float d, KnobStyle style, uint32_t seed, float sc, float angle)
{
    const float m = shadowMargin(d), full = d + 2.0f * m;
    const int S = juce::jmax(4, (int)std::ceil(full * sc));
    juce::Image img = swtd::picture(juce::Image::ARGB, S, S, true);
    const float c = (float)S * 0.5f, R = d * 0.5f * sc;
    Rng rnd(seed);
    const float ex = rnd.range(-0.012f, 0.012f), ey = rnd.range(-0.012f, 0.012f);
    const float tx = rnd.range(-0.03f, 0.03f), ty = rnd.range(-0.03f, 0.03f);
    const float yel = rnd.range(0.0f, 1.0f) * rnd.range(0.0f, 1.0f);
    const float alb = rnd.range(0.86f, 0.91f);
    const float wear = 0.25f + 0.75f * rnd.next() * rnd.range(0.4f, 1.0f);   /* how much it has been played */
    const float kph = rnd.range(0.0f, 6.28f);
    const uint32_t ws = seed * 7u + 3u;
    /* its nicks: where on the edge (in its own frame), how wide */
    float nickA[3], nickW[3];
    const int nNicks = (int)(wear * 3.2f * rnd.next());
    for (int i = 0; i < 3; i++)
        nickA[i] = rnd.range(-3.14f, 3.14f), nickW[i] = rnd.range(0.03f, 0.08f);
    const bool printed = rnd.next() < 0.35f + 0.3f * wear;
    const float pu = rnd.range(-0.3f, 0.3f), pv = rnd.range(-0.3f, 0.3f), pa = rnd.range(0.0f, 3.14f);
    const float ca = std::cos(-angle), sa = std::sin(-angle);
    const int N = 7;
    const float sector = 6.2831853f / (float)N;
    const bool white = style == KS_WHITE || style == KS_WHITE_ROUND, hept = style == KS_WHITE;
    /* the geometry (in R): the collar out to 1, the cap inside it */
    const float collarIn = white ? 0.86f : 0.66f, apo = 0.76f;
    {
        juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
        parallelRows(S, [&](int y) {
            for (int x = 0; x < S; x++) {
                float accR = 0, accG = 0, accB = 0, shSum = 0;
                int body = 0;
                for (int sy = 0; sy < 2; sy++)
                    for (int sx = 0; sx < 2; sx++) {
                        float px = ((float)x + 0.25f + 0.5f * (float)sx - c) / R - ex, py = ((float)y + 0.25f + 0.5f * (float)sy - c) / R - ey;
                        float rho = std::sqrt(px * px + py * py);
                        if (rho > 1.0f) {
                            /* the panel under it: its soft shadow, darkest where it stands */
                            float sh = dropShadow(px, py, 0.09f, 0.15f, 0.55f, 0.62f) + 0.38f * (1.0f - smooth(1.0f, 1.06f, rho));
                            shSum += clamp01(sh);
                            continue;
                        }
                        body++;
                        float qx = px * ca - py * sa, qy = px * sa + py * ca;       /* its own frame (turned) */
                        float th = std::atan2(qx, -qy);                                /* 0: its pointer */
                        float pth = std::atan2(py, px), ct = std::cos(pth), st = std::sin(pth);
                        float r, g, b;
                        /* the cap's outline: a heptagon, corners rounded (the white ones); a circle (the black ones) */
                        float edgeR, hmin = 0.0f, loc = 0.0f;
                        if (hept) {
                            loc = std::fmod(th + sector * 0.5f + 62.83185f, sector) - sector * 0.5f;
                            float rp = apo / std::cos(loc), rc = collarIn - 0.015f, k = 0.10f;
                            hmin = clamp01(0.5f + 0.5f * (rc - rp) / k);
                            edgeR = rc * (1.0f - hmin) + rp * hmin - k * hmin * (1.0f - hmin);
                        } else
                            edgeR = collarIn;
                        if (rho > edgeR) {
                            /* ---- the collar: a knurled ring falling away to the panel, grime deep in its grooves */
                            float t = (rho - edgeR) / (1.0f - edgeR);
                            float a = 0.35f + 0.95f * t * t + (rho > 0.96f ? (rho - 0.96f) * 9.0f : 0.0f);
                            float ph = th * (white ? 40.0f : 30.0f) + kph;
                            float ridge = std::sin(ph);
                            float knurl = smooth(0.0f, 0.25f, t) * (1.0f - smooth(0.85f, 1.0f, t));
                            float tilt = 0.65f * ridge * knurl;
                            V3 n = norm3({std::sin(a) * ct - tilt * st, std::sin(a) * st + tilt * ct, std::cos(a)});
                            float diff = (dot3(n, L) + 0.3f) / 1.3f;
                            float groove = knurl * (0.5f - 0.5f * ridge);                  /* deep in a groove */
                            float ao = 1.0f - 0.32f * groove - 0.3f * (1.0f - smooth(0.0f, 0.18f, t));
                            /* the ridges' tips: polished by fingers (more on a worn knob) */
                            float tip = knurl * smooth(0.6f, 0.95f, ridge);
                            float gloss = 0.08f + 0.35f * wear * tip;
                            float spec = gloss * std::pow(juce::jmax(0.0f, dot3(n, H)), 18.0f + 40.0f * wear * tip)
                                         + 0.6f * gloss * std::pow(juce::jmax(0.0f, dot3(n, HL)), 50.0f);
                            float dirt = groove * (0.15f + 0.45f * wear) * smooth(0.35f, 0.7f, fbm(qx * 9.0f, qy * 9.0f, ws, 3));
                            if (white) {
                                float base = alb * 0.95f;
                                r = base * (0.6f + 0.4f * diff) * ao + spec;
                                g = base * 0.985f * (0.6f + 0.4f * diff) * ao + spec;
                                b = base * (0.95f - 0.07f * yel) * (0.6f + 0.4f * diff) * ao + spec;
                                r += (0.33f - r) * dirt;
                                g += (0.31f - g) * dirt;
                                b += (0.28f - b) * dirt;
                            } else {
                                float v = (0.03f + 0.075f * diff) * ao + spec;
                                v += 0.05f * std::pow(1.0f - n.z, 3.0f);
                                r = v + dirt * 0.06f;
                                g = v * 1.01f + dirt * 0.058f;
                                b = v * 1.04f + dirt * 0.055f;
                            }
                        } else if (white) {
                            /* ---- the white cap: a soft-touch top, dished a little, its faceted sides */
                            float in = edgeR - rho;
                            float faceA = th - loc;
                            float ox = std::sin(faceA) * hmin + std::sin(th) * (1.0f - hmin);
                            float oy = -std::cos(faceA) * hmin - std::cos(th) * (1.0f - hmin);
                            float wx = ox * ca + oy * sa, wy = -ox * sa + oy * ca;      /* outward, in the panel's frame */
                            /* the plastic's fine grain, and its slow unevenness */
                            float gx = fbm(qx * 26.0f, qy * 26.0f, seed + 21u, 2) - 0.5f, gy = fbm(qx * 26.0f + 7.0f, qy * 26.0f, seed + 21u, 2) - 0.5f;
                            const float bevel = 0.17f;
                            V3 n;
                            float bevelT = 0.0f;
                            if (in < bevel) {
                                bevelT = 1.0f - in / bevel;
                                float a = 0.12f + 1.2f * bevelT * bevelT;
                                n = norm3({std::sin(a) * wx + tx + gx * 0.05f, std::sin(a) * wy + ty + gy * 0.05f, std::cos(a)});
                            } else
                                n = norm3({-px * 0.07f + tx + gx * 0.06f, -py * 0.07f + ty + gy * 0.06f, 1.0f});   /* (dished) */
                            /* where fingers hold it: the facet edges near the rim, polished and a touch greyer */
                            float grip = wear * smooth(0.25f, 0.9f, bevelT) * smooth(0.3f, 0.65f, fbm(qx * 3.0f, qy * 3.0f, ws + 5u, 3));
                            float topWorn = wear * 0.5f * (1.0f - smooth(0.0f, 0.5f, rho)) * smooth(0.45f, 0.7f, fbm(qx * 4.0f, qy * 4.0f, ws + 9u, 3));
                            float rough = 1.0f - 0.8f * juce::jmax(grip, topWorn);
                            float diff = (dot3(n, L) + 0.35f) / 1.35f;
                            float spec = (0.10f + 0.35f * (1.0f - rough)) * std::pow(juce::jmax(0.0f, dot3(n, H)), 14.0f + 60.0f * (1.0f - rough));
                            float lamp = (0.14f + 0.6f * (1.0f - rough)) * std::pow(juce::jmax(0.0f, dot3(n, HL)), 40.0f + 120.0f * (1.0f - rough));
                            float ao = 1.0f - 0.22f * (1.0f - smooth(0.0f, 0.06f, in));
                            float sss = 0.05f * bevelT;                                  /* (light through the plastic's edge) */
                            float v = alb * (0.62f + 0.36f * diff) * ao;
                            r = v + spec + lamp + sss * 1.0f;
                            g = v * 0.985f + spec + lamp + sss * 0.95f;
                            b = v * (0.955f - 0.07f * yel) + spec + lamp + sss * 0.85f;
                            /* the grime: in the corner where the cap meets the collar, more on a worn knob */
                            float grime = (1.0f - smooth(0.0f, 0.05f, in)) * (0.25f + 0.55f * wear) * smooth(0.3f, 0.65f, fbm(qx * 7.0f, qy * 7.0f, ws + 2u, 3));
                            grime += grip * 0.12f;
                            r += (0.42f - r) * grime;
                            g += (0.40f - g) * grime;
                            b += (0.36f - b) * grime;
                            /* nicks on its edge: the plastic chipped, rough and shadowed */
                            for (int i = 0; i < nNicks; i++) {
                                float da = std::fabs(std::remainder(th - nickA[i], 6.2831853f));
                                if (da < nickW[i] && in < 0.05f) {
                                    float k2 = (1.0f - da / nickW[i]) * (1.0f - in / 0.05f);
                                    r *= 1.0f - 0.35f * k2;
                                    g *= 1.0f - 0.36f * k2;
                                    b *= 1.0f - 0.38f * k2;
                                }
                            }
                            /* the pointer: a groove filled with black paint, the paint rubbed thin where fingers go */
                            float along = -qy, across = qx;
                            if (along > 0.2f && along < apo - 0.03f && std::fabs(across) < 0.06f) {
                                float e = smooth(0.06f, 0.035f, std::fabs(across)) * smooth(0.2f, 0.24f, along);
                                float paint = 1.0f - wear * 0.95f * smooth(0.4f, 0.68f, fbm(along * 14.0f, across * 30.0f, ws + 13u, 3))
                                                   * (0.4f + 0.6f * smooth(0.3f, apo, along));
                                float pr = 0.05f + (1.0f - paint) * 0.34f, pg = 0.05f + (1.0f - paint) * 0.33f, pb = 0.055f + (1.0f - paint) * 0.31f;
                                /* the groove's lit lip (towards the light) */
                                float lip = smooth(0.035f, 0.055f, std::fabs(across)) * 0.25f;
                                r = r + (pr - r) * e + lip * 0.1f;
                                g = g + (pg - g) * e + lip * 0.1f;
                                b = b + (pb - b) * e + lip * 0.1f;
                            }
                            if (printed && in > bevel * 0.5f) {
                                float ru = (px - pu) / 0.55f, rv = (py - pv) / 0.7f;
                                float u = ru * std::cos(pa) - rv * std::sin(pa), w2 = ru * std::sin(pa) + rv * std::cos(pa);
                                float f = printAt(u, w2, seed + 11u, 7.0f);
                                r -= f * 0.045f;
                                g -= f * 0.047f;
                                b -= f * 0.052f;
                                float sh = f * 0.06f * std::pow(juce::jmax(0.0f, dot3(n, HL)), 8.0f);
                                r += sh;
                                g += sh;
                                b += sh;
                            }
                        } else {
                            /* ---- the black cap: satin, its edge turned and polished; the master's white line */
                            float in = edgeR - rho;
                            float gx = fbm(qx * 22.0f, qy * 22.0f, seed + 21u, 2) - 0.5f;
                            V3 n = in < 0.06f ? norm3({ct * (1.0f - in / 0.06f) * 0.9f + tx, st * (1.0f - in / 0.06f) * 0.9f + ty, 1.0f})
                                              : norm3({px * 0.08f + tx + gx * 0.05f, py * 0.08f + ty, 1.0f});
                            float worn = wear * smooth(0.4f, 0.7f, fbm(qx * 3.5f, qy * 3.5f, ws + 9u, 3));
                            float diff = juce::jmax(0.0f, dot3(n, L));
                            float spec = (0.2f + 0.2f * worn) * std::pow(juce::jmax(0.0f, dot3(n, H)), 24.0f + 50.0f * worn);
                            float lamp = (0.16f + 0.25f * worn) * std::pow(juce::jmax(0.0f, dot3(n, HL)), 50.0f + 80.0f * worn);
                            float v = 0.045f + 0.06f * diff + spec + lamp;
                            r = v;
                            g = v * 1.01f;
                            b = v * 1.04f;
                            if (style == KS_BLACK_POINTER) {
                                float along = -qy, across = qx;
                                if (along > 0.16f && along < edgeR - 0.05f && std::fabs(across) < 0.05f) {
                                    float e = smooth(0.05f, 0.03f, std::fabs(across));
                                    float paint = 1.0f - wear * 0.6f * smooth(0.5f, 0.75f, fbm(along * 14.0f, across * 30.0f, ws + 13u, 3));
                                    r = r + (0.86f * paint + 0.1f - r) * e;
                                    g = g + (0.85f * paint + 0.1f - g) * e;
                                    b = b + (0.82f * paint + 0.1f - b) * e;
                                }
                            }
                        }
                        accR += r;
                        accG += g;
                        accB += b;
                    }
                float shadowA = shSum / 4.0f, cov = (float)body / 4.0f;
                if (body > 0) {
                    float r = accR / (float)body, g = accG / (float)body, b = accB / (float)body;
                    float a = cov + shadowA * (1.0f - cov);
                    float k = a > 0.0f ? cov / a : 0.0f;
                    put(bd, x, y, r * k, g * k, b * k, a);
                } else if (shadowA > 0.002f)
                    put(bd, x, y, 0.08f, 0.07f, 0.06f, shadowA);
            }
    });
    }
    juce::Graphics g(img);
    /* the arcs scratched into its top by turning (they turn with it): fine, pale on black, grey on white */
    {
        const float capR = white ? apo * 0.92f : collarIn * 0.95f;
        int n = (int)(wear * 7.0f * rnd.range(0.4f, 1.0f));
        for (int i = 0; i < n; i++) {
            float rr = rnd.range(0.25f, capR) * R, a0 = rnd.range(0.0f, 6.28f) - angle, len = rnd.range(0.25f, 0.9f);
            juce::Path p;
            p.addCentredArc(c + ex * R, c + ey * R, rr, rr, 0.0f, a0, a0 + len, true);
            g.setColour(white ? juce::Colour::fromFloatRGBA(0.35f, 0.34f, 0.31f, rnd.range(0.05f, 0.12f))
                              : juce::Colours::white.withAlpha(rnd.range(0.04f, 0.10f)));
            g.strokePath(p, juce::PathStrokeType(rnd.range(0.25f, 0.45f) * sc));
        }
    }
    /* dust: a speck or two on the cap, more caught in the collar */
    int nd = (int)(rnd.next() * 3.0f + wear * 3.0f);
    for (int i = 0; i < nd; i++) {
        bool inCollar = i >= 2 || rnd.next() < 0.5f;
        float a = rnd.range(0.0f, 6.28f), rr = (inCollar ? rnd.range(collarIn + 0.02f, 0.97f) : rnd.range(0.1f, apo * 0.9f)) * R;
        float px = c + std::cos(a) * rr, py = c + std::sin(a) * rr, s = rnd.range(0.18f, 0.42f) * sc;
        g.setColour(juce::Colours::black.withAlpha(0.1f));
        g.fillEllipse(px - s + s * 0.5f, py - s + s * 0.7f, 2 * s, 2 * s);
        float tone = white ? rnd.range(0.55f, 0.7f) : rnd.range(0.55f, 0.72f);
        g.setColour(juce::Colour::fromFloatRGBA(tone, tone * 0.98f, tone * 0.94f, rnd.range(0.35f, 0.7f)));
        g.fillEllipse(px - s, py - s, 2 * s, 2 * s);
    }
    juce::ignoreUnused(pu, pv);
    return img;
}

/* ================================================================================= the buttons === */
juce::Image renderRectButton(float w, float h, uint32_t seed, float sc, juce::Colour lit, float litAmount, bool dark)
{
    const float m = shadowMargin(h) + (litAmount > 0.0f ? h * 0.35f : 0.0f);
    const int SW = juce::jmax(4, (int)std::ceil((w + 2 * m) * sc)), SH = juce::jmax(4, (int)std::ceil((h + 2 * m) * sc));
    juce::Image img = swtd::picture(juce::Image::ARGB, SW, SH, true);
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    const float cx = (float)SW * 0.5f, cy = (float)SH * 0.5f, U = sc;
    const float hw = w * 0.5f, hh = h * 0.5f, rad = h * 0.16f;
    Rng rnd(seed);
    const float tone = rnd.range(-0.015f, 0.015f);
    const float lr = lit.getFloatRed(), lg = lit.getFloatGreen(), lb = lit.getFloatBlue();
    parallelRows(SH, [&](int y) {
        for (int x = 0; x < SW; x++) {
            float r = 0, g = 0, b = 0, sh = 0, glow = 0;
            int body = 0;
            for (int sy = 0; sy < 2; sy++)
                for (int sx = 0; sx < 2; sx++) {
                    float px = ((float)x + 0.25f + 0.5f * (float)sx - cx) / U, py = ((float)y + 0.25f + 0.5f * (float)sy - cy) / U;
                    float dd = boxDist(px, py, hw, hh, rad);
                    if (dd > 0.0f) {
                        /* the gap round it in the panel (dark), its shadow, its light leaking out when lit */
                        float gap = dd < 0.9f ? 0.55f : 0.0f;
                        sh += clamp01(juce::jmax(gap, boxShadow(px, py, hw, hh, rad, 0.9f, 1.4f, 3.5f, 0.45f)));
                        if (litAmount > 0.0f)
                            glow += litAmount * 0.45f * std::exp(-dd * 0.5f);
                        continue;
                    }
                    body++;
                    /* the rubber: a soft rounded top */
                    float in = -dd, bevel = juce::jmin(3.2f, hh * 0.45f);
                    float ex = px - juce::jlimit(-hw + rad + bevel, hw - rad - bevel, px), ey = py - juce::jlimit(-hh + rad + bevel, hh - rad - bevel, py);
                    float el = std::sqrt(ex * ex + ey * ey);
                    V3 n{0, 0, 1};
                    if (in < bevel && el > 0.0f) {
                        float t = 1.0f - in / bevel, a = 1.1f * t * t;
                        n = norm3({std::sin(a) * ex / el, std::sin(a) * ey / el, std::cos(a)});
                    }
                    float diff = (dot3(n, L) + 0.5f) / 1.5f;
                    float spec = 0.10f * std::pow(juce::jmax(0.0f, dot3(n, H)), 12.0f);
                    float lamp = 0.10f * std::pow(juce::jmax(0.0f, dot3(n, HL)), 30.0f);
                    float grain = (h01(x * 2 + sx, y * 2 + sy, seed) - 0.5f) * 0.025f;
                    float vr, vg, vb;
                    if (dark) {
                        vr = 0.26f, vg = 0.27f, vb = 0.29f;
                    } else {
                        vr = 0.67f + tone, vg = 0.70f + tone, vb = 0.73f + tone;
                    }
                    float k = 0.72f + 0.3f * diff;
                    float rr = vr * k + spec + lamp + grain, gg = vg * k + spec + lamp + grain, bb = vb * k + spec + lamp + grain;
                    if (litAmount > 0.0f) {
                        /* the light through the rubber: brightest in its middle, its colour */
                        float e = litAmount * (0.75f + 0.25f * smooth(0.0f, juce::jmin(hw, hh), in));
                        rr = rr * (1.0f - e) + (lr * 0.9f + 0.18f) * e * (0.85f + 0.2f * diff) + spec;
                        gg = gg * (1.0f - e) + (lg * 0.9f + 0.18f) * e * (0.85f + 0.2f * diff) + spec;
                        bb = bb * (1.0f - e) + (lb * 0.9f + 0.18f) * e * (0.85f + 0.2f * diff) + spec;
                    }
                    r += rr;
                    g += gg;
                    b += bb;
                }
            float cov = (float)body / 4.0f, sa = sh / 4.0f, ga = glow / 4.0f;
            if (body > 0) {
                float a = cov + sa * (1.0f - cov), k = cov / a;
                put(bd, x, y, r / (float)body * k, g / (float)body * k, b / (float)body * k, a);
            } else if (ga > 0.004f && sa < 0.5f)
                put(bd, x, y, lr, lg, lb, juce::jmin(0.6f, ga) * (1.0f - sa));
            else if (sa > 0.002f)
                put(bd, x, y, 0.08f, 0.07f, 0.06f, sa);
        }
    });
    return img;
}

juce::Image renderRoundButton(float d, uint32_t seed, float sc, juce::Colour ring, juce::Colour lit, float litAmount, bool dark)
{
    const float m = shadowMargin(d) + d * 0.35f;
    const int S = juce::jmax(4, (int)std::ceil((d + 2 * m) * sc));
    juce::Image img = swtd::picture(juce::Image::ARGB, S, S, true);
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    const float c = (float)S * 0.5f, R = d * 0.5f * sc;
    Rng rnd(seed);
    const float tone = rnd.range(-0.015f, 0.015f);
    const bool hasRing = !ring.isTransparent();
    parallelRows(S, [&](int y) {
        for (int x = 0; x < S; x++) {
            float r = 0, g = 0, b = 0, sh = 0, rg = 0, glow = 0;
            int body = 0;
            for (int sy = 0; sy < 2; sy++)
                for (int sx = 0; sx < 2; sx++) {
                    float px = ((float)x + 0.25f + 0.5f * (float)sx - c) / R, py = ((float)y + 0.25f + 0.5f * (float)sy - c) / R;
                    float rho = std::sqrt(px * px + py * py);
                    if (rho > 1.0f) {
                        float gap = rho < 1.06f ? 0.6f : 0.0f;
                        sh += clamp01(juce::jmax(gap, dropShadow(px, py, 0.06f, 0.1f, 0.35f, 0.45f)));
                        if (hasRing && rho > 1.12f && rho < 1.32f)
                            rg += smooth(1.12f, 1.14f, rho) * (1.0f - smooth(1.30f, 1.32f, rho));
                        if (litAmount > 0.0f)
                            glow += litAmount * 0.5f * std::exp(-(rho - 1.0f) * 3.0f);
                        continue;
                    }
                    body++;
                    V3 n = norm3({px * 0.55f, py * 0.55f, std::sqrt(juce::jmax(0.05f, 1.0f - 0.5f * rho * rho))});
                    float diff = (dot3(n, L) + 0.5f) / 1.5f;
                    float spec = 0.12f * std::pow(juce::jmax(0.0f, dot3(n, H)), 14.0f) + 0.12f * std::pow(juce::jmax(0.0f, dot3(n, HL)), 40.0f);
                    float v = dark ? 0.22f : 0.68f + tone;
                    float k = 0.72f + 0.3f * diff;
                    float rr = v * k + spec, gg = v * 1.03f * k + spec, bb = v * 1.07f * k + spec;
                    if (litAmount > 0.0f) {
                        float e = litAmount * (0.8f + 0.2f * (1.0f - rho));
                        rr = rr * (1.0f - e) + (lit.getFloatRed() * 0.9f + 0.15f) * e + spec;
                        gg = gg * (1.0f - e) + (lit.getFloatGreen() * 0.9f + 0.15f) * e + spec;
                        bb = bb * (1.0f - e) + (lit.getFloatBlue() * 0.9f + 0.15f) * e + spec;
                    }
                    r += rr;
                    g += gg;
                    b += bb;
                }
            float cov = (float)body / 4.0f, sa = sh / 4.0f, ra = rg / 4.0f, ga = glow / 4.0f;
            if (body > 0) {
                float a = cov + sa * (1.0f - cov), k = cov / a;
                put(bd, x, y, r / (float)body * k, g / (float)body * k, b / (float)body * k, a);
            } else if (ra > 0.0f) {
                /* the printed ring: the paint's sheen in it, worn a little in places */
                float wear = smooth(0.62f, 0.8f, fbm((float)x * 0.2f, (float)y * 0.2f, seed + 3u, 3));
                put(bd, x, y, ring.getFloatRed(), ring.getFloatGreen(), ring.getFloatBlue(), ra * (1.0f - 0.5f * wear));
            } else if (ga > 0.004f && sa < 0.5f)
                put(bd, x, y, lit.getFloatRed(), lit.getFloatGreen(), lit.getFloatBlue(), juce::jmin(0.6f, ga));
            else if (sa > 0.002f)
                put(bd, x, y, 0.08f, 0.07f, 0.06f, sa);
        }
    });
    return img;
}

/* ================================================================================== the toggles === */
/* A bat-handle toggle switch, traced as a solid in light: the washer, the hex nut (its corners rounded off, as
 * turned nuts are), the threaded bushing, and the polished lever leaning on its pivot - seen from above and a little
 * from the front, so a lever leaning away looks long and one leaning towards you short. Chrome and nickel reflect a
 * studio around them: the key light's soft box, the lamp, the room, and the panel's own colour below. Its shadow
 * falls soft on the panel. Every point of it computed (signed distances marched), 2 x 2 samples a pixel. */
namespace
{
struct TgScene {
    V3 a, b;          /* the lever's base and tip */
    float nutRot = 0.0f;
    V3 panel{0.45f, 0.33f, 0.06f};
};
inline V3 v3(float x, float y, float z) { return {x, y, z}; }
inline V3 sub3(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 add3(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 mul3(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float len3(V3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
inline float len2(float x, float y) { return std::sqrt(x * x + y * y); }
/* a hexagon (2D, apothem r) */
inline float sdHex(float px, float py, float r)
{
    const float kx = -0.866025404f, ky = 0.5f, kz = 0.577350269f;
    px = std::fabs(px), py = std::fabs(py);
    float d = 2.0f * std::min(kx * px + ky * py, 0.0f);
    px -= d * kx, py -= d * ky;
    px -= juce::jlimit(-kz * r, kz * r, px);
    py -= r;
    return len2(px, py) * (py > 0.0f ? 1.0f : -1.0f);
}
/* a cone with rounded ends between a (radius r1) and b (radius r2) */
inline float sdRoundCone(V3 p, V3 a, V3 b, float r1, float r2)
{
    V3 ba = sub3(b, a);
    float l2 = dot3(ba, ba), rr = r1 - r2, a2 = l2 - rr * rr, il2 = 1.0f / l2;
    V3 pa = sub3(p, a);
    float y = dot3(pa, ba), z = y - l2;
    V3 xv = sub3(mul3(pa, l2), mul3(ba, y));
    float x2 = dot3(xv, xv), y2 = y * y * l2, z2 = z * z * l2;
    float k = (rr > 0 ? 1.0f : -1.0f) * rr * rr * x2;
    if ((z > 0 ? 1.0f : -1.0f) * a2 * z2 > k)
        return std::sqrt(x2 + z2) * il2 - r2;
    if ((y > 0 ? 1.0f : -1.0f) * a2 * y2 < k)
        return std::sqrt(x2 + y2) * il2 - r1;
    return (std::sqrt(x2 * a2 * il2) + y * rr) * il2 - r1;
}
/* an upright cylinder from z0 to z1, its edges rounded by e */
inline float sdCyl(V3 p, float r, float z0, float z1, float e)
{
    float dx = len2(p.x, p.y) - (r - e), dz = std::fabs(p.z - (z0 + z1) * 0.5f) - ((z1 - z0) * 0.5f - e);
    return std::min(std::max(dx, dz), 0.0f) + len2(std::max(dx, 0.0f), std::max(dz, 0.0f)) - e;
}
constexpr float NUT_Z0 = 0.5f, NUT_Z1 = 3.1f, BUSH_Z1 = 6.0f;
/* the scene: its distance, and which part (1 washer, 2 nut, 3 bushing, 4 lever) */
inline float tgMap(const TgScene &s, V3 p, int &id)
{
    float best = 1e9f;
    /* the washer */
    float dw = sdCyl(p, 7.7f, 0.0f, NUT_Z0, 0.15f);
    if (dw < best)
        best = dw, id = 1;
    /* the nut: a hexagon, its top corners turned off round */
    float cr = std::cos(s.nutRot), sr = std::sin(s.nutRot);
    float hx = p.x * cr - p.y * sr, hy = p.x * sr + p.y * cr;
    float dh = sdHex(hx, hy, 6.4f);
    float dz = std::fabs(p.z - (NUT_Z0 + NUT_Z1) * 0.5f) - (NUT_Z1 - NUT_Z0) * 0.5f;
    float dn = std::max(dh, dz);
    float turned = len2(p.x, p.y) + (p.z - NUT_Z1 + 0.6f) * 1.1f - 7.35f;     /* (the chamfer: a cone, the corners only) */
    dn = std::max(dn, turned);
    if (dn < best)
        best = dn, id = 2;
    /* the bushing: threads round it, a turned rim on top */
    if (p.z > NUT_Z1 - 0.5f) {
        float thread = 0.22f * std::fabs(std::sin((p.z + std::atan2(p.y, p.x) * 0.09f) * 9.0f));
        float db = sdCyl(p, 4.3f - thread, NUT_Z1 - 0.5f, BUSH_Z1, 0.35f);
        if (db < best)
            best = db, id = 3;
    }
    /* the lever: a collar in the bushing, then the bat - thin at its foot, full at its rounded head */
    float dl = std::min(sdRoundCone(p, s.a, add3(s.a, mul3(sub3(s.b, s.a), 0.10f)), 2.35f, 2.2f),
                        sdRoundCone(p, add3(s.a, mul3(sub3(s.b, s.a), 0.08f)), s.b, 1.25f, 1.95f));
    if (dl < best)
        best = dl, id = 4;
    return best;
}
inline float tgDist(const TgScene &s, V3 p)
{
    int id;
    return tgMap(s, p, id);
}
inline V3 tgNormal(const TgScene &s, V3 p)
{
    const float e = 0.02f;
    return norm3({tgDist(s, add3(p, v3(e, 0, 0))) - tgDist(s, sub3(p, v3(e, 0, 0))),
                  tgDist(s, add3(p, v3(0, e, 0))) - tgDist(s, sub3(p, v3(0, e, 0))),
                  tgDist(s, add3(p, v3(0, 0, e))) - tgDist(s, sub3(p, v3(0, 0, e)))});
}
/* a soft shadow towards a light */
inline float tgShadow(const TgScene &s, V3 p, V3 l)
{
    float res = 1.0f, t = 0.05f;
    for (int i = 0; i < 40 && t < 30.0f; ++i) {
        float h = tgDist(s, add3(p, mul3(l, t)));
        res = std::min(res, 7.0f * h / t);
        if (res < 0.01f)
            return 0.0f;
        t += juce::jlimit(0.08f, 1.2f, h);
    }
    return clamp01(res);
}
/* the room the chrome reflects: the key light's soft box upper left, the lamp upper right, a window strip, the
 * ceiling's dim grey; below the horizon the panel's colour */
inline V3 tgEnv(const TgScene &s, V3 r)
{
    /* the room, as chrome shows it: mostly dark, with bright things in it. Below the horizon the panel (its colour,
     * darkened in the metal); round the horizon the walls - dark, with a big window upper left and a smaller one to
     * the right; above, a large soft box over the desk and the lamp. Hard, bright edges against the dark: chrome. */
    float az = std::atan2(r.y, r.x);
    auto win = [&](float centre, float width, float zlo, float zhi) {
        float d = std::fabs(std::remainder(az - centre, 6.2831853f));
        return smooth(width, width * 0.8f, d) * smooth(zlo - 0.05f, zlo + 0.02f, r.z) * (1.0f - smooth(zhi - 0.02f, zhi + 0.05f, r.z));
    };
    if (r.z < 0.0f) {
        /* the panel in the metal: dark close by (the switch's own shadow, the grime round it), lighter and more its
         * colour further off, towards the horizon */
        float far = smooth(-0.9f, -0.05f, r.z);
        V3 pc = add3(mul3(s.panel, 0.12f + 0.45f * far), v3(0.05f + 0.1f * far, 0.05f + 0.1f * far, 0.055f + 0.1f * far));
        float edge = 0.6f * std::exp(-std::fabs(r.z) * 12.0f) * (0.5f + win(-2.25f, 0.9f, -1.0f, 1.0f));
        return add3(pc, v3(edge, edge * 0.97f, edge * 0.9f));
    }
    float v = 0.30f + 0.12f * clamp01(-std::cos(az + 0.8f)) - 0.12f * r.z;   /* (a lit room: grey walls, lighter towards the key light) */
    v += 1.7f * win(-2.25f, 0.55f, 0.02f, 0.55f);                          /* the big window, upper left */
    v += 0.9f * win(-0.55f, 0.22f, 0.05f, 0.35f);                          /* a small one, upper right */
    v += 0.35f * win(1.6f, 0.9f, 0.0f, 0.18f);                             /* a pale wall behind you */
    float box = smooth(0.80f, 0.90f, dot3(r, norm3({-0.25f, -0.3f, 1.0f})));
    v += 1.5f * box;                                                       /* the soft box over the desk */
    v += 3.0f * smooth(0.975f, 0.992f, dot3(r, LAMP));                     /* the lamp */
    return {v * 1.0f, v * 0.99f, v * 1.02f};
}
} // namespace

juce::Image renderToggle(float sc, int position, int positions, int variant, juce::Colour panelUnder)
{
    const float WU = 40.0f, HU = 54.0f;                  /* the picture, in units; the switch at its centre */
    const int SW = juce::jmax(4, (int)std::ceil(WU * sc)), SH = juce::jmax(4, (int)std::ceil(HU * sc));
    juce::Image img = swtd::picture(juce::Image::ARGB, SW, SH, true);
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    TgScene s;
    s.nutRot = 0.13f + 0.37f * (float)variant;
    s.panel = {panelUnder.getFloatRed(), panelUnder.getFloatGreen(), panelUnder.getFloatBlue()};
    /* the lever: up (-y on the panel), down, or (three positions) straight */
    float lean = positions == 3 ? (position == 0 ? -1.0f : (position == 1 ? 0.0f : 1.0f)) : (position == 0 ? -1.0f : 1.0f);
    const float th = 0.42f * lean + 0.015f * (float)(variant - 1), len = 15.5f;
    s.a = v3(0.0f, 0.0f, 5.2f);
    s.b = add3(s.a, v3(0.012f * (float)(variant - 1) * len, std::sin(th) * len, std::cos(th) * len));
    /* the view: from above, a little from the front (a point at height h shows h * 0.5 further up) */
    const V3 rd = norm3({0.0f, -0.5f, -1.0f});
    const float ZT = 24.0f;
    const V3 Ldir = norm3({-0.4f, -0.5f, 1.25f});      /* (the shadows: from the key light, its broad box higher up) */
    parallelRows(SH, [&](int y) {
        for (int x = 0; x < SW; ++x) {
            float accR = 0, accG = 0, accB = 0, cov = 0, shA = 0;
            for (int sy = 0; sy < 2; ++sy)
                for (int sx = 0; sx < 2; ++sx) {
                    float px = ((float)x + 0.25f + 0.5f * (float)sx) / sc - WU * 0.5f;
                    float py = ((float)y + 0.25f + 0.5f * (float)sy) / sc - HU * 0.5f + 5.0f;
                    /* the ray: through the panel point (px, py) at z = 0, from above it along rd */
                    V3 ro = v3(px, py + rd.y / rd.z * ZT, ZT);
                    float t = 0.0f;
                    int id = 0;
                    bool hit = false;
                    /* (quickly past what is far from the switch) */
                    if (len2(px, py) > 26.0f) {
                        continue;
                    }
                    for (int i = 0; i < 90; ++i) {
                        V3 p = add3(ro, mul3(rd, t));
                        if (p.z < -0.01f)
                            break;
                        float d = tgMap(s, p, id);
                        if (d < 0.004f) {
                            hit = true;
                            break;
                        }
                        t += d * 0.9f;
                        if (t > 60.0f)
                            break;
                    }
                    if (!hit) {
                        /* the panel: the switch's shadow on it, soft, darker close to the washer */
                        V3 pp = v3(px, py, 0.0f);
                        float sh = 1.0f - tgShadow(s, add3(pp, v3(0, 0, 0.02f)), Ldir);
                        float ao = std::exp(-std::max(0.0f, len2(px, py) - 7.7f) * 1.1f) * 0.25f;
                        shA += clamp01(sh * 0.55f + ao);
                        continue;
                    }
                    V3 p = add3(ro, mul3(rd, t));
                    V3 n = tgNormal(s, p);
                    V3 v = mul3(rd, -1.0f);
                    V3 r = sub3(rd, mul3(n, 2.0f * dot3(rd, n)));
                    float cosv = clamp01(dot3(n, v));
                    /* the materials: polished chrome (lever), bright nickel (nut), satin (bushing, washer) */
                    float rough = id == 4 ? 0.04f : (id == 2 ? 0.18f : (id == 3 ? 0.35f : 0.5f));
                    V3 base = id == 4 ? v3(0.92f, 0.91f, 0.90f) : (id == 2 ? v3(0.86f, 0.85f, 0.83f) : v3(0.78f, 0.77f, 0.75f));
                    /* (the lever, round and polished, catches the room all round it: what would mirror the panel
                     * right below it mirrors the walls and windows instead - as a chrome bat always looks lit) */
                    V3 rl = r;
                    if (id == 4 && rl.z < 0.0f)
                        rl = norm3({rl.x, rl.y, -rl.z * 0.3f});
                    V3 env = tgEnv(s, rl);
                    /* (rougher metal: the room blurred - a few reflections around the mirror direction) */
                    if (rough > 0.1f) {
                        V3 e2 = tgEnv(s, norm3(add3(rl, v3(rough, 0, 0)))), e3 = tgEnv(s, norm3(add3(rl, v3(-rough, 0, 0)))),
                           e4 = tgEnv(s, norm3(add3(rl, v3(0, rough, 0)))), e5 = tgEnv(s, norm3(add3(rl, v3(0, -rough, rough))));
                        env = mul3(add3(add3(env, e2), add3(add3(e3, e4), e5)), 0.2f);
                    }
                    float fres = 0.6f + 0.4f * std::pow(1.0f - cosv, 5.0f);
                    float shadow = 0.35f + 0.65f * tgShadow(s, add3(p, mul3(n, 0.05f)), Ldir);
                    float diff = clamp01(dot3(n, Ldir)) * shadow;
                    /* occlusion: deep in the nut's corners, in the threads, at the lever's foot */
                    float occ = clamp01(tgDist(s, add3(p, mul3(n, 0.6f))) / 0.6f);
                    occ = 0.45f + 0.55f * occ;
                    /* the threads' grime, the nut's wear; turning marks on the flat faces (fine rings) */
                    float grime = id == 3 ? 0.25f * (1.0f - occ) : 0.0f;
                    if ((id == 1 || id == 2) && n.z > 0.9f) {
                        float rr2 = len2(p.x, p.y);
                        float rings = 0.5f + 0.5f * std::sin(rr2 * 26.0f + 3.0f * std::sin(rr2 * 2.3f + (float)variant));
                        env = mul3(env, 0.82f + 0.3f * rings);
                    }
                    V3 c = v3(base.x * (env.x * fres * (0.75f + 0.25f * shadow) + 0.12f * diff),
                              base.y * (env.y * fres * (0.75f + 0.25f * shadow) + 0.12f * diff),
                              base.z * (env.z * fres * (0.75f + 0.25f * shadow) + 0.12f * diff));
                    c = mul3(c, occ * (1.0f - grime));
                    /* tone: soft roll-off of the hottest highlights (the metal never clips flat white) */
                    auto tone = [](float u) { return u / (1.0f + 0.35f * u); };
                    accR += tone(c.x) * 1.18f;
                    accG += tone(c.y) * 1.18f;
                    accB += tone(c.z) * 1.18f;
                    cov += 1.0f;
                }
            float covA = cov / 4.0f, sa = shA / 4.0f;
            if (cov > 0.0f) {
                float a = covA + sa * (1.0f - covA), k = a > 0.0f ? covA / a : 0.0f;
                put(bd, x, y, accR / cov * k, accG / cov * k, accB / cov * k, a);
            } else if (sa > 0.003f)
                put(bd, x, y, 0.06f, 0.045f, 0.02f, sa);
        }
    });
    return img;
}

/* ==================================================================================== the keys === */
/* A mechanical key's cap seen from above: the skirt tapering up to a smaller top, the top dished (a cylinder, as
 * on a row profile), the plastic's fine texture; the top shinier where fingers have polished it, grime in the
 * skirt's corners. pressed 0..1: it sits lower (its shadow shorter, its top a little darker). */
juce::Image renderKey(float w, float h, uint32_t seed, float sc, bool dark, float pressed)
{
    const float m = shadowMargin(h);
    const int SW = juce::jmax(4, (int)std::ceil((w + 2 * m) * sc)), SH = juce::jmax(4, (int)std::ceil((h + 2 * m) * sc));
    juce::Image img = swtd::picture(juce::Image::ARGB, SW, SH, true);
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    const float cx = (float)SW * 0.5f, cy = (float)SH * 0.5f;
    const float hw = w * 0.5f, hh = h * 0.5f, rad = 2.2f;
    const float tw = hw - w * 0.13f, th = hh - h * 0.15f, tOff = -h * 0.04f;    /* the top, a little to the back */
    Rng rnd(seed);
    const float tone = rnd.range(-0.012f, 0.012f), shine = rnd.range(0.2f, 1.0f);
    const float sh = 1.0f - 0.6f * pressed;
    parallelRows(SH, [&](int y) {
        for (int x = 0; x < SW; x++) {
            float r = 0, g = 0, b = 0, sa = 0;
            int body = 0;
            for (int sy = 0; sy < 2; sy++)
                for (int sx = 0; sx < 2; sx++) {
                    float px = ((float)x + 0.25f + 0.5f * (float)sx - cx) / sc, py = ((float)y + 0.25f + 0.5f * (float)sy - cy) / sc;
                    float dd = boxDist(px, py, hw, hh, rad);
                    if (dd > 0.0f) {
                        sa += clamp01(boxShadow(px, py, hw, hh, rad, 1.2f * sh, 2.2f * sh, 5.0f * sh + 1.0f, 0.55f));
                        continue;
                    }
                    body++;
                    float dt = boxDist(px, py - tOff, tw, th, rad + 1.0f);
                    V3 n;
                    float topK = 0.0f;
                    if (dt > 0.0f) {
                        /* the skirt: sloping down and out from the top's edge */
                        float qx = std::fabs(px) - tw, qy = std::fabs(py - tOff) - th;
                        float ex = qx > 0.0f ? (px < 0 ? -1.0f : 1.0f) * qx : 0.0f, ey = qy > 0.0f ? ((py - tOff) < 0 ? -1.0f : 1.0f) * qy : 0.0f;
                        float el = std::sqrt(ex * ex + ey * ey) + 1e-4f;
                        float a = 0.95f;
                        n = norm3({std::sin(a) * ex / el, std::sin(a) * ey / el, std::cos(a)});
                    } else {
                        /* the top: dished across (a cylinder), its rim rounded */
                        float u = px / tw;
                        n = norm3({-u * 0.28f, 0.0f, 1.0f});
                        float in = -dt;
                        if (in < 1.4f) {
                            float qx = std::fabs(px) - (tw - rad - 1.0f), qy = std::fabs(py - tOff) - (th - rad - 1.0f);
                            float ex = qx > 0.0f ? (px < 0 ? -1.0f : 1.0f) : 0.0f, ey = qy > 0.0f ? ((py - tOff) < 0 ? -1.0f : 1.0f) : 0.0f;
                            float t = 1.0f - in / 1.4f;
                            n = norm3({n.x + ex * t * 0.7f, ey * t * 0.7f, n.z});
                        }
                        topK = 1.0f;
                    }
                    float tex = fbm(px * 1.4f, py * 1.4f, seed, 2) - 0.5f;
                    n = norm3({n.x + tex * 0.05f, n.y + (fbm(px * 1.4f + 9.0f, py * 1.4f, seed, 2) - 0.5f) * 0.05f, n.z});
                    float diff = (dot3(n, L) + 0.35f) / 1.35f;
                    float pol = topK * shine * smooth(0.3f, 0.7f, fbm(px * 0.25f, py * 0.25f, seed + 3u, 2));
                    float spec = (0.06f + 0.18f * pol) * std::pow(juce::jmax(0.0f, dot3(n, H)), 16.0f + 40.0f * pol)
                                 + (0.08f + 0.2f * pol) * std::pow(juce::jmax(0.0f, dot3(n, HL)), 30.0f + 60.0f * pol);
                    float base = dark ? 0.075f : 0.70f + tone;
                    float v = base * (0.62f + 0.42f * diff) * (1.0f - 0.08f * pressed);
                    float grime = (1.0f - topK) * smooth(0.55f, 0.8f, fbm(px * 0.6f, py * 0.6f, seed + 7u, 2)) * (dark ? 0.0f : 0.12f);
                    r += v * 1.0f + spec - grime;
                    g += v * (dark ? 1.0f : 1.005f) + spec - grime;
                    b += v * (dark ? 1.05f : 1.02f) + spec - grime * 1.2f;
                }
            float cov = (float)body / 4.0f, s2 = sa / 4.0f;
            if (body > 0) {
                float a = cov + s2 * (1.0f - cov), k = cov / a;
                put(bd, x, y, r / (float)body * k, g / (float)body * k, b / (float)body * k, a);
            } else if (s2 > 0.002f)
                put(bd, x, y, 0.12f, 0.08f, 0.0f, s2);
        }
    });
    return img;
}

/* ==================================================================================== the pads === */
juce::Image renderPad(float w, float h, uint32_t seed, float sc, float glow)
{
    const float m = 6.0f;
    const int SW = juce::jmax(4, (int)std::ceil((w + 2 * m) * sc)), SH = juce::jmax(4, (int)std::ceil((h + 2 * m) * sc));
    juce::Image img = swtd::picture(juce::Image::ARGB, SW, SH, true);
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    const float cx = (float)SW * 0.5f, cy = (float)SH * 0.5f;
    const float hw = w * 0.5f, hh = h * 0.5f;
    /* the well in the panel (a bezel lit white-blue from below), the pad in it */
    const float wellR = 5.5f, padIn = 3.0f, padR = 4.5f;
    Rng rnd(seed);
    const float worn = rnd.range(0.0f, 1.0f);
    parallelRows(SH, [&](int y) {
        for (int x = 0; x < SW; x++) {
            float r = 0, g = 0, b = 0, a = 0;
            for (int sy = 0; sy < 2; sy++)
                for (int sx = 0; sx < 2; sx++) {
                    float px = ((float)x + 0.25f + 0.5f * (float)sx - cx) / sc, py = ((float)y + 0.25f + 0.5f * (float)sy - cy) / sc;
                    float dWell = boxDist(px, py, hw, hh, wellR);
                    if (dWell > 0.0f) {
                        float sh = boxShadow(px, py, hw, hh, wellR, 0.0f, 0.0f, 3.0f, 0.25f);
                        float gl = 0.35f + 0.65f * glow;
                        float e = gl * 0.30f * std::exp(-dWell * 0.8f);
                        r += 0.75f * e;
                        g += 0.85f * e;
                        b += 1.0f * e;
                        a += juce::jmax(sh, e);
                        continue;
                    }
                    float dPad = boxDist(px, py, hw - padIn, hh - padIn, padR);
                    if (dPad > 0.0f) {
                        /* the backlight between the well's wall and the pad: white with a cold tint, stronger when hit */
                        float t = dPad / padIn;
                        float gl = (0.9f + 0.25f * glow) * (1.0f - 0.45f * t);
                        float side = 0.85f + 0.15f * (py / hh);              /* (the LED's lower) */
                        r += (0.78f * gl + 0.12f) * side;
                        g += (0.88f * gl + 0.13f) * side;
                        b += (1.0f * gl + 0.16f) * side;
                        a += 1.0f;
                        continue;
                    }
                    /* the pad: black silicone, a soft dome, a fine matte texture; shinier where struck */
                    float in = -dPad, bevel = 4.0f;
                    float ex = px - juce::jlimit(-hw + padIn + padR + bevel, hw - padIn - padR - bevel, px);
                    float ey = py - juce::jlimit(-hh + padIn + padR + bevel, hh - padIn - padR - bevel, py);
                    float el = std::sqrt(ex * ex + ey * ey);
                    V3 n{0, 0, 1};
                    if (in < bevel && el > 0.0f) {
                        float tt = 1.0f - in / bevel, an = 1.0f * tt * tt;
                        n = norm3({std::sin(an) * ex / el, std::sin(an) * ey / el, std::cos(an)});
                    }
                    float tex = fbm(px * 0.9f, py * 0.9f, seed, 2);
                    n = norm3({n.x + (tex - 0.5f) * 0.15f, n.y + (fbm(px * 0.9f + 5.0f, py * 0.9f, seed, 2) - 0.5f) * 0.15f, n.z});
                    float struck = worn * std::exp(-(px * px + (py + 6.0f) * (py + 6.0f)) / (hw * hw * 0.35f));
                    float diff = juce::jmax(0.0f, dot3(n, L));
                    float spec = (0.05f + 0.1f * struck) * std::pow(juce::jmax(0.0f, dot3(n, H)), 8.0f);
                    float lamp = (0.06f + 0.12f * struck) * std::pow(juce::jmax(0.0f, dot3(n, HL)), 20.0f);
                    float rim = (1.0f - smooth(0.0f, 2.5f, in)) * (0.25f + 0.4f * glow);   /* the backlight on its edge */
                    float v = 0.035f + 0.045f * diff + spec + lamp;
                    r += v + rim * 0.7f;
                    g += v * 1.01f + rim * 0.8f;
                    b += v * 1.05f + rim * 0.95f;
                    a += 1.0f;
                }
            if (a > 0.0f) {
                float al = a / 4.0f;
                put(bd, x, y, r / 4.0f / al, g / 4.0f / al, b / 4.0f / al, al);
            }
        }
    });
    return img;
}
} // namespace dfui

/* ============================================================================ V0LT: the rack === */
namespace dfui
{
namespace
{
/* brushed, anodized aluminium: the grain runs along x; its normal tilts a little with each streak */
inline float brushed(float ux, float uy, uint32_t s)
{
    float a = vnoise(ux * 0.012f, uy * 2.6f, s) - 0.5f;
    float b = vnoise(ux * 0.05f, uy * 7.0f, s + 3u) - 0.5f;
    float c = vnoise(ux * 0.4f, uy * 19.0f, s + 7u) - 0.5f;
    return a * 0.5f + b * 0.35f + c * 0.25f;
}
} // namespace

juce::Image renderRack(float w, float h, float sc, const std::vector<RackModule> &mods, const std::vector<juce::Point<float>> &hot,
                       juce::Rectangle<float> area)
{
    if (area.isEmpty())
        area = {0.0f, 0.0f, w, h};
    const int W = juce::jmax(4, (int)std::ceil(area.getWidth() * sc)), Hh = juce::jmax(4, (int)std::ceil(area.getHeight() * sc));
    juce::Image img = swtd::picture(juce::Image::RGB, W, Hh, false);
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    const WearGrid wg(w, h, hot, 34.0f, 30.0f);
    const float cheek = RACK_CHEEK, railH = RACK_RAIL;
    const float lampX = 0.74f * w, lampY = 0.06f * h;
    parallelRows(Hh, [&](int y) {
        const float uy = area.getY() + ((float)y + 0.5f) / sc;
        for (int x = 0; x < W; x++) {
            const float ux = area.getX() + ((float)x + 0.5f) / sc;
            float r, g, b;
            const float sd = std::min(ux, w - ux);
            /* ---- the case's ends: steel, black powder coat (a fine, even texture, a dull sheen) */
            if (sd < cheek) {
                float t = sd / cheek;
                float a = (1.0f - smooth(0.0f, 0.35f, t)) * 1.0f;
                float tex = fbm(ux * 1.4f, uy * 1.4f, 901u, 2) - 0.5f;
                V3 n = norm3({(ux < w * 0.5f ? -1.0f : 1.0f) * std::sin(a) + tex * 0.12f, tex * 0.12f, std::cos(a)});
                float diff = 0.5f + 0.5f * juce::jmax(0.0f, dot3(n, L));
                float spec = 0.05f * std::pow(juce::jmax(0.0f, dot3(n, H)), 14.0f) + 0.07f * std::pow(juce::jmax(0.0f, dot3(n, HL)), 30.0f);
                float v = 0.045f * diff + spec;
                if (cheek - sd < 1.2f)
                    v *= 0.45f;
                bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(clamp01(v), clamp01(v * 0.99f), clamp01(v * 1.02f), 1.0f));
                continue;
            }
            /* which module is here (and how far from its edge) */
            const RackModule *m = nullptr;
            for (auto &mm : mods)
                if (mm.r.contains(ux, uy)) {
                    m = &mm;
                    break;
                }
            if (m == nullptr) {
                /* ---- between the modules: the rails (aluminium, a threaded strip in their channel), the dark case
                 * behind, the modules' shadows on both */
                const bool rail = uy < railH || uy > h - railH;
                float v;
                if (rail) {
                    float ry = uy < railH ? uy : h - uy;   /* from the case's edge */
                    float prof = std::sin(ry / railH * 3.14159f);
                    float chan = smooth(railH * 0.34f, railH * 0.4f, ry) * (1.0f - smooth(railH * 0.62f, railH * 0.68f, ry));
                    V3 n = norm3({0.0f, (uy < h * 0.5f ? 1.0f : -1.0f) * (0.4f - prof * 0.4f), 1.0f});
                    float diff = 0.55f + 0.45f * juce::jmax(0.0f, dot3(n, L));
                    float br = 0.36f + 0.05f * brushed(ux, uy * 0.2f, 311u);
                    v = br * diff * (1.0f - 0.55f * chan);
                    /* the threaded strip's holes in the channel */
                    float hx = std::fmod(ux, 5.08f) - 2.54f;
                    if (chan > 0.5f && std::fabs(hx) < 1.0f)
                        v *= 0.55f;
                } else
                    v = 0.012f + 0.01f * fbm(ux * 0.05f, uy * 0.05f, 77u, 2);
                /* the modules' shadow falls to the right and down into the gap */
                float near = 9.0f;
                for (auto &mm : mods) {
                    float dx = ux - mm.r.getRight(), dy = 0.0f;
                    if (uy < mm.r.getY() || uy > mm.r.getBottom())
                        dy = uy < mm.r.getY() ? mm.r.getY() - uy : uy - mm.r.getBottom();
                    if (dx >= 0.0f && dx < near && dy < 1.0f)
                        near = dx;
                    float dl = mm.r.getX() - ux;
                    if (dl >= 0.0f && dl < near * 0.5f && dy < 1.0f)
                        near = dl * 2.0f;
                }
                v *= 0.35f + 0.65f * smooth(0.0f, 9.0f, near);
                bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(clamp01(v), clamp01(v), clamp01(v * 1.03f), 1.0f));
                continue;
            }
            /* ---- a module's panel: 2 mm aluminium, brushed along its length, anodized a deep graphite; its edges
             * broken (a bright line where the light catches the chamfer) */
            const auto &R = m->r;
            const float ex = std::min(ux - R.getX(), R.getRight() - ux), ey = std::min(uy - R.getY(), R.getBottom() - uy);
            const float ed = std::min(ex, ey);
            const uint32_t ms = m->seed;
            float gr = brushed(ux + (float)(ms % 97u) * 13.0f, uy, 500u + ms);
            V3 n = norm3({0.0f, gr * 0.22f, 1.0f});
            if (ed < 1.3f) {
                /* the chamfer */
                float a = (1.0f - ed / 1.3f) * 0.9f;
                float dx = ex < ey ? (ux - R.getX() < R.getRight() - ux ? -1.0f : 1.0f) : 0.0f;
                float dy = ex < ey ? 0.0f : (uy - R.getY() < R.getBottom() - uy ? -1.0f : 1.0f);
                n = norm3({dx * std::sin(a), dy * std::sin(a), std::cos(a)});
            }
            float diff = juce::jmax(0.0f, dot3(n, L));
            float light = 1.0f - 0.08f * (ux / w) - 0.12f * (uy / h);
            const juce::Colour base = m->tint;
            float k = (0.78f + 0.3f * diff) * light * (1.0f + 0.3f * gr);
            r = base.getFloatRed() * k;
            g = base.getFloatGreen() * k;
            b = base.getFloatBlue() * k;
            /* the lamp on brushed metal: drawn out along the grain into a long, soft streak - and broken where the
             * anodizing is a little duller */
            float lx = (ux - lampX) / (0.55f * w), ly = (uy - lampY) / (0.16f * h);
            float spot = std::exp(-(lx * lx + ly * ly) * 1.6f);
            float dull = smooth(0.35f, 0.75f, fbm(ux * 0.01f + 5.0f, uy * 0.02f, 515u + ms, 3));
            float aniso = std::pow(juce::jmax(0.0f, dot3(n, HL)), 6.0f) * (0.6f + 0.8f * (gr + 0.5f));
            float sheen = spot * (0.025f + 0.05f * aniso) * (1.0f - 0.7f * dull);
            float keyGlint = 0.03f * std::pow(juce::jmax(0.0f, dot3(n, H)), 30.0f);
            r += sheen * 0.95f + keyGlint;
            g += sheen * 0.97f + keyGlint;
            b += sheen + keyGlint;
            if (ed < 1.3f) {
                float e = std::pow(juce::jmax(0.0f, dot3(n, H)), 8.0f) * 0.4f + std::pow(juce::jmax(0.0f, dot3(n, HL)), 20.0f) * 0.25f;
                r += e * 0.9f, g += e * 0.9f, b += e;
            }
            /* use: a faint grey film where hands rest (on dark anodizing, skin grease shows lighter), dust in the
             * corners, the anodizing rubbed thin at the edges */
            float wear = wg.at(ux, uy);
            float film = wear * (0.012f + 0.02f * fbm(ux * 0.08f, uy * 0.08f, 55u + ms, 3));
            float corner = 0.03f * (1.0f - smooth(0.0f, 12.0f, ed)) * fbm(ux * 0.2f, uy * 0.2f, 818u, 2);
            r += film + corner, g += film + corner, b += film * 1.05f + corner;
            float rub = smooth(0.82f, 0.9f, fbm(ux * 0.4f, uy * 0.4f, 919u + ms, 3)) * (1.0f - smooth(0.0f, 3.5f, ed));
            if (rub > 0.0f) {
                float metal = 0.42f + 0.2f * diff;
                r += (metal - r) * rub, g += (metal - g) * rub, b += (metal * 1.02f - b) * rub;
            }
            float grit = (h01((int)(ux * 2.0f), (int)(uy * 2.0f), 17u) - 0.5f) * 0.012f;
            bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(clamp01(r + grit), clamp01(g + grit), clamp01(b + grit), 1.0f));
        }
    });
    return img;
}

/* a mounting screw (M3, pan head, Phillips), zinc plated, a nylon washer under it; turned as it was left */
juce::Image renderScrew(float d, uint32_t seed, float sc)
{
    const float m = shadowMargin(d) * 0.5f, full = d + 2.0f * m;
    const int S = juce::jmax(4, (int)std::ceil(full * sc));
    juce::Image img = swtd::picture(juce::Image::ARGB, S, S, true);
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    Rng rnd(seed);
    const float c = (float)S * 0.5f, R = d * 0.5f * sc;
    const float rot = rnd.range(0.0f, 1.57f), tone = rnd.range(0.82f, 1.0f), scuff = rnd.range(0.0f, 1.0f);
    const float ca = std::cos(rot), sa = std::sin(rot);
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++) {
            float accR = 0, accG = 0, accB = 0, accA = 0;
            for (int sy = 0; sy < 2; sy++)
                for (int sx = 0; sx < 2; sx++) {
                    float px = ((float)x + 0.25f + 0.5f * sx - c) / R, py = ((float)y + 0.25f + 0.5f * sy - c) / R;
                    float rho = std::sqrt(px * px + py * py);
                    if (rho > 1.0f) {
                        float sh = dropShadow(px, py, 0.08f, 0.12f, 0.35f, 0.55f);
                        accA += clamp01(sh);
                        continue;
                    }
                    float r, g, b;
                    if (rho > 0.86f) {
                        /* the washer: white nylon gone grey */
                        float t = (rho - 0.86f) / 0.14f;
                        float v = 0.42f + 0.1f * (1.0f - t);
                        r = v, g = v * 0.98f, b = v * 0.94f;
                    } else {
                        /* the dome of the head */
                        float q = rho / 0.86f;
                        float a = q * q * 0.9f;
                        float ct = rho > 1e-4f ? px / rho : 0.0f, st = rho > 1e-4f ? py / rho : 0.0f;
                        V3 n = norm3({std::sin(a) * ct, std::sin(a) * st, std::cos(a)});
                        /* the cross */
                        float qx = px * ca - py * sa, qy = px * sa + py * ca;
                        float arm = std::min(std::fabs(qx), std::fabs(qy));
                        float len = std::max(std::fabs(qx), std::fabs(qy));
                        bool slot = arm < 0.1f && len < 0.55f;
                        float diff = juce::jmax(0.0f, dot3(n, L));
                        float spec = 0.55f * std::pow(juce::jmax(0.0f, dot3(n, H)), 24.0f) + 0.35f * std::pow(juce::jmax(0.0f, dot3(n, HL)), 40.0f);
                        float v = (0.32f + 0.38f * diff) * tone + spec * (1.0f - 0.4f * scuff * fbm(px * 6.0f, py * 6.0f, seed, 2));
                        if (slot) {
                            float depth = 1.0f - arm / 0.1f;
                            v *= 0.22f + 0.3f * (1.0f - depth) + (qx + qy > 0.0f ? 0.1f : 0.0f);
                        }
                        r = v * 0.98f, g = v, b = v * 1.03f;
                    }
                    accR += r, accG += g, accB += b, accA += 1.0f;
                }
            if (accA <= 0.0f)
                continue;
            int bodyN = 0;
            (void)bodyN;
            float a = accA / 4.0f;
            float sum = accR + accG + accB;
            if (sum <= 0.0f) {
                bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(0, 0, 0, a * 0.9f));
                continue;
            }
            /* (shadow pixels counted only in alpha: the colour is the lit parts', averaged) */
            float lit = 0.0f;
            for (int sy = 0; sy < 2; sy++)
                for (int sx = 0; sx < 2; sx++) {
                    float px = ((float)x + 0.25f + 0.5f * sx - c) / R, py = ((float)y + 0.25f + 0.5f * sy - c) / R;
                    lit += px * px + py * py <= 1.0f ? 1.0f : 0.0f;
                }
            lit = juce::jmax(1.0f, lit);
            bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(clamp01(accR / lit), clamp01(accG / lit), clamp01(accB / lit), clamp01(a)));
        }
    return img;
}

/* a 3.5 mm jack as on every Eurorack module: the knurled nut, the black bushing, the hole; with a patch cable's plug
 * in it (plug: its colour) - its moulded grip seen end on, the strain relief, the cable bending down and hanging out of
 * the picture's bottom */
juce::Image renderJack(float sc, bool plugged, juce::Colour plug, uint32_t seed)
{
    const float W = JACK_W, Hh = JACK_H;
    const int Wi = juce::jmax(4, (int)std::ceil(W * sc)), Hi = juce::jmax(4, (int)std::ceil(Hh * sc));
    juce::Image img = swtd::picture(juce::Image::ARGB, Wi, Hi, true);
    Rng rnd(seed);
    const float cx = W * 0.5f, cy = JACK_CY;
    const float kph = rnd.range(0.0f, 6.28f), tone = rnd.range(0.85f, 1.0f);
    const float NUT = 14.5f, BUSH = 9.0f, HOLE = 6.4f;   /* radii, units (4 units a millimetre) */
    {
        juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
        parallelRows(Hi, [&](int y) {
            for (int x = 0; x < Wi; x++) {
                float ux = ((float)x + 0.5f) / sc - cx, uy = ((float)y + 0.5f) / sc - cy;
                float rho = std::sqrt(ux * ux + uy * uy);
                float ct = rho > 1e-4f ? ux / rho : 0.0f, st = rho > 1e-4f ? uy / rho : 0.0f;
                if (rho > NUT) {
                    float sh = dropShadow(ux / NUT, uy / NUT, 0.07f, 0.11f, 0.35f, 0.55f);
                    if (sh > 0.002f)
                        bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(0, 0, 0, clamp01(sh)));
                    continue;
                }
                float r, g, b;
                if (rho > BUSH) {
                    /* the nut: nickel-plated, a flat top ring, knurled round its rim */
                    float t = (rho - BUSH) / (NUT - BUSH);
                    float knurl = smooth(0.62f, 0.78f, t);
                    float ridge = std::sin(std::atan2(uy, ux) * 36.0f + kph);
                    float a = 0.05f + knurl * (0.55f + 0.25f * ridge) + (t > 0.93f ? (t - 0.93f) * 10.0f : 0.0f) + (t < 0.06f ? (0.06f - t) * 6.0f : 0.0f);
                    float sgn = t < 0.06f ? -1.0f : 1.0f;
                    V3 n = norm3({sgn * std::sin(a) * ct - 0.4f * ridge * knurl * st, sgn * std::sin(a) * st + 0.4f * ridge * knurl * ct, std::cos(a)});
                    float diff = juce::jmax(0.0f, dot3(n, L));
                    float spec = 0.8f * std::pow(juce::jmax(0.0f, dot3(n, H)), 26.0f) + 0.6f * std::pow(juce::jmax(0.0f, dot3(n, HL)), 50.0f);
                    float env = 0.22f + 0.22f * (0.5f - 0.5f * n.y) + 0.05f * (fbm(ux * 0.6f, uy * 0.6f, seed, 2) - 0.5f);
                    float v = (env + 0.32f * diff) * tone + spec;
                    v *= 1.0f - 0.3f * knurl * (0.5f - 0.5f * ridge);
                    /* (a ring of grime where it meets the panel) */
                    v *= 1.0f - 0.25f * smooth(0.9f, 1.0f, t) * (0.5f + 0.5f * fbm(ux, uy, seed + 3u, 2));
                    r = v * 0.97f, g = v * 0.98f, b = v;
                } else if (rho > HOLE) {
                    /* the bushing: black plastic, its lip rounded into the hole */
                    float t = (rho - HOLE) / (BUSH - HOLE);
                    float a = (1.0f - t) * 0.9f;
                    V3 n = norm3({-std::sin(a) * ct, -std::sin(a) * st, std::cos(a)});
                    float diff = juce::jmax(0.0f, dot3(n, L));
                    float v = 0.035f + 0.05f * diff + 0.18f * std::pow(juce::jmax(0.0f, dot3(n, H)), 22.0f);
                    r = v, g = v, b = v * 1.06f;
                } else {
                    /* the hole: the contact's spring catching a little light deep inside */
                    float v = 0.008f + 0.03f * std::exp(-((ux - 1.5f) * (ux - 1.5f) + (uy + 1.0f) * (uy + 1.0f)) * 0.5f);
                    r = g = b = v;
                }
                bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(clamp01(r), clamp01(g), clamp01(b), 1.0f));
            }
        });
    }
    if (!plugged)
        return img;
    const float PR = 12.5f, RELIEF = 7.4f, CR = 5.0f;
    const float sway = rnd.range(-5.0f, 5.0f), bulge = rnd.range(0.6f, 1.4f);
    auto centreAt = [&](float uy) {
        /* the cable's path: straight down, drifting aside as it falls */
        float t = juce::jmax(0.0f, uy) / (Hh - cy);
        return sway * t * t * bulge;
    };
    /* the cable (and its shadow on the panel), under the plug */
    juce::Image cab = swtd::picture(juce::Image::ARGB, Wi, Hi, true);
    {
        juce::Image::BitmapData bd(cab, juce::Image::BitmapData::writeOnly);
        const uint32_t cs = seed * 3u + 1u;
        parallelRows(Hi, [&](int y) {
            float uy = ((float)y + 0.5f) / sc - cy;
            if (uy < 0.0f)
                return;
            /* the strain relief: a rubber sleeve tapering from the plug into the cable */
            float rr = CR + (RELIEF - CR) * (1.0f - smooth(PR * 0.6f, PR + 14.0f, uy));
            for (int x = 0; x < Wi; x++) {
                float ux = ((float)x + 0.5f) / sc - cx - centreAt(uy);
                float q = ux / rr;
                /* the shadow: down and to the right, soft */
                float sq = (ux - 3.0f) / (rr + 2.5f);
                float shadow = std::fabs(sq) < 1.0f ? 0.5f * (1.0f - sq * sq) : 0.0f;
                if (std::fabs(q) > 1.0f) {
                    if (shadow > 0.01f)
                        bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(0, 0, 0, shadow));
                    continue;
                }
                float nz = std::sqrt(1.0f - q * q);
                float tex = (fbm(ux * 0.8f, uy * 0.15f, cs, 2) - 0.5f) * 0.06f;   /* (the sleeve's faint ribs, the cable's sheen) */
                V3 n = norm3({q, tex, nz});
                float diff = juce::jmax(0.0f, dot3(n, L));
                bool sleeve = uy < PR + 14.0f && rr > CR + 0.3f;
                float spec = (sleeve ? 0.10f : 0.22f) * std::pow(juce::jmax(0.0f, dot3(n, H)), sleeve ? 10.0f : 22.0f)
                             + 0.12f * std::pow(juce::jmax(0.0f, dot3(n, HL)), 30.0f);
                float k = (0.28f + 0.72f * diff) * (sleeve ? 0.55f : 0.85f);
                juce::Colour c = sleeve ? plug.darker(0.6f) : plug;
                bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(clamp01(c.getFloatRed() * k + spec), clamp01(c.getFloatGreen() * k + spec),
                                                                    clamp01(c.getFloatBlue() * k + spec), 1.0f));
            }
        });
    }
    /* the plug's grip, end on: a moulded cylinder, ribbed round its side, its back a shallow dome */
    juce::Image pl = swtd::picture(juce::Image::ARGB, Wi, Hi, true);
    {
        juce::Image::BitmapData bd(pl, juce::Image::BitmapData::writeOnly);
        parallelRows(Hi, [&](int y) {
            for (int x = 0; x < Wi; x++) {
                float ux = ((float)x + 0.5f) / sc - cx, uy = ((float)y + 0.5f) / sc - cy;
                float rho = std::sqrt(ux * ux + uy * uy);
                if (rho > PR + 3.0f)
                    continue;
                if (rho > PR) {
                    /* its shadow on the nut and the panel */
                    float sh = dropShadow(ux / PR, uy / PR, 0.08f, 0.12f, 0.24f, 0.6f);
                    if (sh > 0.01f)
                        bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(0, 0, 0, clamp01(sh)));
                    continue;
                }
                float ct = rho > 1e-4f ? ux / rho : 0.0f, st = rho > 1e-4f ? uy / rho : 0.0f;
                float t = rho / PR;
                float a = t < 0.78f ? t * 0.35f : 0.27f + (t - 0.78f) / 0.22f * 1.1f;
                float rib = std::sin(std::atan2(uy, ux) * 16.0f) * smooth(0.8f, 0.9f, t);
                V3 n = norm3({std::sin(a) * ct - 0.3f * rib * st, std::sin(a) * st + 0.3f * rib * ct, std::cos(a)});
                float diff = juce::jmax(0.0f, dot3(n, L));
                float spec = 0.3f * std::pow(juce::jmax(0.0f, dot3(n, H)), 24.0f) + 0.2f * std::pow(juce::jmax(0.0f, dot3(n, HL)), 40.0f);
                float k = 0.38f + 0.62f * diff;
                /* where the cable leaves: a darker ring, the cable's end */
                if (rho < RELIEF + 0.8f) {
                    float u = rho / (RELIEF + 0.8f);
                    k *= 0.55f + 0.35f * u;
                    spec *= 0.5f;
                }
                bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(clamp01(plug.getFloatRed() * k + spec), clamp01(plug.getFloatGreen() * k + spec),
                                                                    clamp01(plug.getFloatBlue() * k + spec), 1.0f));
            }
        });
    }
    {
        juce::Graphics g(img);
        g.drawImageAt(cab, 0, 0);
        g.drawImageAt(pl, 0, 0);
    }
    return img;
}

/* a 3 mm LED in its hole: tinted plastic, dark when off; lit, its colour and a glow round it */
juce::Image renderLed(float d, juce::Colour c, float level, float sc)
{
    const float full = d * 3.2f;
    const int S = juce::jmax(4, (int)std::ceil(full * sc));
    juce::Image img = swtd::picture(juce::Image::ARGB, S, S, true);
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    const float cc = (float)S * 0.5f, R = d * 0.5f * sc;
    level = clamp01(level);
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++) {
            float px = ((float)x + 0.5f - cc) / R, py = ((float)y + 0.5f - cc) / R;
            float rho = std::sqrt(px * px + py * py);
            if (rho > 1.0f) {
                /* the glow on the panel */
                float gl = level * 0.55f * std::exp(-(rho - 1.0f) * 1.6f);
                float sh = rho < 1.25f ? 0.5f * (1.25f - rho) / 0.25f : 0.0f;
                if (gl > 0.004f)
                    bd.setPixelColour(x, y, c.withAlpha(clamp01(gl)));
                else if (sh > 0.0f)
                    bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(0, 0, 0, sh));
                continue;
            }
            float a = rho * rho * 0.9f;
            float ct = rho > 1e-4f ? px / rho : 0.0f, st = rho > 1e-4f ? py / rho : 0.0f;
            V3 n = norm3({std::sin(a) * ct, std::sin(a) * st, std::cos(a)});
            float spec = 0.55f * std::pow(juce::jmax(0.0f, dot3(n, H)), 40.0f) + 0.3f * std::pow(juce::jmax(0.0f, dot3(n, HL)), 60.0f);
            float off = 0.1f + 0.06f * juce::jmax(0.0f, dot3(n, L));
            float core = level * (0.75f + 0.5f * (1.0f - rho));
            float r = c.getFloatRed() * (off * 0.7f + core) + spec + level * 0.35f * (1.0f - rho);
            float g = c.getFloatGreen() * (off * 0.7f + core) + spec + level * 0.35f * (1.0f - rho);
            float b = c.getFloatBlue() * (off * 0.7f + core) + spec + level * 0.35f * (1.0f - rho);
            bd.setPixelColour(x, y, juce::Colour::fromFloatRGBA(clamp01(r), clamp01(g), clamp01(b), 1.0f));
        }
    return img;
}
} // namespace dfui
