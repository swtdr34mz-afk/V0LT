/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (V0LT) */
#include "Cal.h"
#include <algorithm>
#include <cstdio>
#include <sstream>

namespace volt
{
/* ================================================================================== the pitch === */
namespace
{
/* the squared difference of x against itself, tau later, over len samples */
double diffAt(const std::vector<float> &x, int tau, int len)
{
    double s = 0.0;
    const float *a = x.data(), *b = x.data() + tau;
    for (int i = 0; i < len; ++i) {
        double d = (double)a[i] - (double)b[i];
        s += d * d;
    }
    return s;
}
/* the minimum of three values at -1, 0, +1: where it lies between them */
double parabola(double a, double b, double c)
{
    double den = a - 2.0 * b + c;
    if (std::fabs(den) < 1e-18)
        return 0.0;
    double o = 0.5 * (a - c) / den;
    return o < -1.0 ? -1.0 : o > 1.0 ? 1.0 : o;
}
} // namespace

Pitch detectPitch(const float *in, int n, double sr, double fmin, double fmax)
{
    Pitch r;
    if (in == nullptr || n < 256 || sr <= 0.0)
        return r;
    double mean = 0.0;
    for (int i = 0; i < n; ++i)
        mean += in[i];
    mean /= n;
    std::vector<float> x((size_t)n);
    double e = 0.0;
    for (int i = 0; i < n; ++i) {
        x[(size_t)i] = (float)(in[i] - mean);
        e += (double)x[(size_t)i] * x[(size_t)i];
    }
    r.rms = std::sqrt(e / n);
    if (r.rms < 0.0015)
        return r;

    /* 1. the period, roughly: YIN - first at the full rate for the high notes (short lags, exact), then on a copy
     * brought down to about 24 kHz for the rest (fast; there, a high note's period falls between the samples) */
    auto yin = [&](const std::vector<float> &y, int m, double srd, double lowHz, double highHz, double &clarity) -> double {
        const int tauMax = std::min((int)(srd / lowHz) + 2, m / 3);
        const int tauMin = std::max(2, (int)(srd / highHz));
        if (tauMax <= tauMin + 3)
            return 0.0;
        const int W = std::min(m - tauMax - 1, std::max(2048, (int)(2.5 * tauMax)));
        std::vector<double> cm((size_t)tauMax + 1, 1.0);
        double run = 0.0;
        for (int t = 1; t <= tauMax; ++t) {
            double d = diffAt(y, t, W);
            run += d;
            cm[(size_t)t] = run > 0.0 ? d * t / run : 1.0;
        }
        /* the first dip that is nearly as deep as the deepest (a high note's period falls between two samples, so
         * its first dip is shallower than at two or four periods) */
        double gmin = 1e9;
        for (int t = tauMin; t < tauMax; ++t)
            gmin = std::min(gmin, cm[(size_t)t]);
        if (gmin > 0.3)
            return 0.0;
        const double thr = std::min(0.45, std::max(0.12, gmin + 0.25));
        int best = -1;
        for (int t = tauMin; t < tauMax; ++t)
            if (cm[(size_t)t] < thr) {
                while (t + 1 < tauMax && cm[(size_t)t + 1] < cm[(size_t)t])
                    ++t;
                best = t;
                break;
            }
        if (best < 0)
            return 0.0;
        clarity = std::max(0.0, 1.0 - cm[(size_t)best]);
        double p = best;
        if (best > 1 && best < tauMax)
            p += parabola(cm[(size_t)best - 1], cm[(size_t)best], cm[(size_t)best + 1]);
        return p;
    };
    double p = yin(x, n, sr, std::max(fmin, 600.0), fmax, r.clarity);
    if (p <= 0.0) {
        const int k = std::max(1, (int)std::floor(sr / 22000.0));
        const int m = n / k;
        std::vector<float> y((size_t)m);
        for (int i = 0; i < m; ++i) {
            double s = 0.0;
            for (int j = 0; j < k; ++j)
                s += x[(size_t)(i * k + j)];
            y[(size_t)i] = (float)(s / k);
        }
        p = yin(y, m, sr / k, fmin, std::min(fmax, 900.0), r.clarity) * k;
    }
    if (p <= 0.0)
        return r;

    /* 2. the period, exactly: the lag of many periods at once, so a sub-sample error is divided by their number. In
     * steps, so the count never slips by a whole period. */
    const int L = std::max(64, std::min((int)(2.0 * p) + 8, n / 4));
    for (double M : {1.0, 4.0, 16.0, 64.0, 256.0, 1024.0, 4096.0}) {
        if (M * p + 4 + L >= n)
            break;
        int c = (int)std::lround(M * p);
        int lo = std::max(2, c - 3), hi = c + 3;
        if (hi + L + 1 >= n)
            break;
        double bv = 1e300;
        int bt = c;
        std::vector<double> dv((size_t)(hi - lo + 1));
        for (int t = lo; t <= hi; ++t) {
            dv[(size_t)(t - lo)] = diffAt(x, t, L);
            if (dv[(size_t)(t - lo)] < bv) {
                bv = dv[(size_t)(t - lo)];
                bt = t;
            }
        }
        double tau = bt;
        if (bt > lo && bt < hi)
            tau += parabola(dv[(size_t)(bt - lo - 1)], dv[(size_t)(bt - lo)], dv[(size_t)(bt - lo + 1)]);
        p = tau / M;
    }
    /* the longest lag the buffer holds */
    {
        double M = std::floor((n - L - 8) / p);
        if (M > 1.0) {
            int c = (int)std::lround(M * p);
            int lo = c - 2, hi = c + 2;
            if (lo > 2 && hi + L + 1 < n) {
                double a = diffAt(x, c - 1, L), b = diffAt(x, c, L), d = diffAt(x, c + 1, L);
                if (b <= a && b <= d)
                    p = (c + parabola(a, b, d)) / M;
            }
        }
    }
    if (p <= 0.0)
        return r;
    r.hz = sr / p;
    if (r.hz < fmin * 0.9 || r.hz > fmax * 1.1)
        r.hz = 0.0;
    return r;
}

/* =================================================================================== the table === */
float CalTable::digitalFor(float o) const
{
    if (!valid || std::fabs(slope) < 1e-12f)
        return 0.0f;
    if (n < 2)
        return (o - icpt) / slope;
    if (o <= oct[0])
        return d[0] + (o - oct[0]) / slope;
    if (o >= oct[n - 1])
        return d[n - 1] + (o - oct[n - 1]) / slope;
    for (int i = 0; i + 1 < n; ++i)
        if (o <= oct[i + 1]) {
            float span = oct[i + 1] - oct[i];
            float t = span > 1e-6f ? (o - oct[i]) / span : 0.0f;
            return d[i] + (d[i + 1] - d[i]) * t;
        }
    return d[n - 1];
}

float CalTable::octFor(float dv) const
{
    if (!valid)
        return 0.0f;
    if (n < 2)
        return icpt + slope * dv;
    /* (the points are in order of pitch; their digital values run up or down with it) */
    const bool up = d[n - 1] > d[0];
    auto before = [&](float a, float b) { return up ? a <= b : a >= b; };
    if (before(dv, d[0]))
        return oct[0] + (dv - d[0]) * slope;
    if (before(d[n - 1], dv))
        return oct[n - 1] + (dv - d[n - 1]) * slope;
    for (int i = 0; i + 1 < n; ++i)
        if (before(dv, d[i + 1])) {
            float span = d[i + 1] - d[i];
            float t = std::fabs(span) > 1e-9f ? (dv - d[i]) / span : 0.0f;
            return oct[i] + (oct[i + 1] - oct[i]) * t;
        }
    return oct[n - 1];
}

std::string CalTable::toText() const
{
    if (!valid)
        return {};
    std::ostringstream s;
    s.precision(9);
    s << "V0LTCAL1 " << n << ' ' << slope << ' ' << icpt << ' ' << maxErr << ' ' << input;
    for (int i = 0; i < n; ++i)
        s << ' ' << d[i] << ' ' << oct[i] << ' ' << errCents[i];
    s << " |" << when;
    return s.str();
}

CalTable CalTable::fromText(const std::string &t)
{
    CalTable c;
    auto bar = t.find('|');
    std::istringstream s(t.substr(0, bar));
    std::string tag;
    s >> tag;
    if (tag != "V0LTCAL1")
        return c;
    s >> c.n >> c.slope >> c.icpt >> c.maxErr >> c.input;
    if (!s || c.n < 2 || c.n > MAXCAL || std::fabs(c.slope) < 1e-12f || !std::isfinite(c.slope))
        return CalTable();
    for (int i = 0; i < c.n; ++i)
        s >> c.d[i] >> c.oct[i] >> c.errCents[i];
    if (!s)
        return CalTable();
    for (int i = 0; i + 1 < c.n; ++i)
        if (!(c.oct[i + 1] > c.oct[i]))
            return CalTable();
    if (bar != std::string::npos)
        c.when = t.substr(bar + 1);
    c.valid = true;
    return c;
}

/* ===================================================================================== the plan === */
void CalPlan::start()
{
    st = MEASURE;
    phase = 0;
    out = 0.0f;
    settleS = 0.6;     /* (the first one: the VCO, the interface and the DAW's routing find their feet) */
    pts.clear();
    plan.clear();
    planIdx = 0;
    planned = 2;
    table = CalTable();
    msg = "Listening at 0 V ...";
}

void CalPlan::fail(const std::string &m)
{
    st = FAILED;
    msg = m;
    out = 0.0f;
}

void CalPlan::next()
{
    out = plan[planIdx];
    settleS = 0.3;
    char b[64];
    std::snprintf(b, sizeof b, "Measuring %d of %d ...", (int)pts.size() + 1, planned);
    msg = b;
}

void CalPlan::heard(const Pitch &p)
{
    if (st != MEASURE)
        return;
    if (phase == 0) {
        if (p.hz <= 0.0) {
            fail(p.rms < 0.0015 ? "Nothing heard on the input. Patch the VCO's audio out into the interface input V0LT listens to (CAL IN), and turn the VCO up."
                                : "A sound, but no clear pitch. Use the VCO's saw, square or sine on its own: no filter sweep, no FM, no other sound on that input.");
            return;
        }
        f0 = (float)p.hz;
        pts.push_back({0.0f, f0});
        phase = 1;
        out = 0.05f;
        settleS = 0.35;
        msg = "Measuring 2 ...";
        return;
    }
    if (phase == 1) {
        if (p.hz <= 0.0) {
            fail("The pitch got lost after the first step. Is the VCO's range at its limit? Tune it to the middle of its range and try again.");
            return;
        }
        float o = std::log2((float)p.hz / f0);
        if (std::fabs(o) < 0.03f) {
            fail("The pitch does not follow this jack. Patch this OUT into the VCO's 1 V/oct input, route V0LT's output to that interface output, and ARM the outputs.");
            return;
        }
        upv = 0.05f / o;   /* digital units per volt (= per octave, a 1 V/oct VCO) */
        const float fs = 1.0f / std::fabs(upv);
        if (fs < 0.8f || fs > 40.0f) {
            char b[200];
            std::snprintf(b, sizeof b, "The pitch moved, but not like 1 V/oct (%.1f V full scale would be needed). Check that the jack goes into the 1 V/oct input, not an FM input.", fs);
            fail(b);
            return;
        }
        pts.push_back({0.05f, (float)p.hz});
        /* every whole volt the interface and the VCO reach (the VCO between 16 Hz and 6 kHz, heard well) */
        for (int v = -4; v <= 8; ++v) {
            if (v == 0)
                continue;
            float dv = (float)v * upv;
            float f = f0 * std::pow(2.0f, (float)v);
            if (std::fabs(dv) > 0.97f || f < 16.0f || f > 6000.0f)
                continue;
            plan.push_back(dv);
        }
        if (plan.size() < 2) {
            fail("Too few octaves to measure: the VCO sits near the end of its range. Tune it to about 100-300 Hz and try again.");
            return;
        }
        if (plan.size() > (size_t)(MAXCAL - 3))
            plan.resize((size_t)(MAXCAL - 3));
        planned = 2 + (int)plan.size();
        phase = 2;
        planIdx = 0;
        next();
        return;
    }
    if (phase == 2) {
        float want = f0 * std::pow(2.0f, plan[planIdx] / upv);
        if (p.hz > 0.0 && std::fabs(1200.0f * std::log2((float)p.hz / want)) < 400.0f)
            pts.push_back({plan[planIdx], (float)p.hz});
        ++planIdx;
        if (planIdx < plan.size()) {
            next();
            return;
        }
        if ((int)pts.size() < 4 || (int)pts.size() < (planned * 2) / 3) {
            fail("Too many steps without a clear pitch. Use a plain waveform, no filter or envelope on it, and keep the VCO's level up.");
            return;
        }
        /* the last voltage, held: a DC-coupled output keeps it, an AC-coupled one lets it fall back to 0 V */
        holdHz = pts.back().hz;
        out = pts.back().d;
        phase = 3;
        settleS = 2.0;
        msg = "Holding the voltage (checking it is DC-coupled) ...";
        return;
    }
    if (phase == 3) {
        if (p.hz <= 0.0 || std::fabs(1200.0f * std::log2((float)p.hz / holdHz)) > 40.0f) {
            fail("The pitch slid while V0LT held the voltage: this interface output is AC-coupled (or something in the DAW filters it). Use a DC-coupled output.");
            return;
        }
        finish();
    }
}

void CalPlan::finish()
{
    std::vector<Point> v = pts;
    std::sort(v.begin(), v.end(), [](const Point &a, const Point &b) { return a.hz < b.hz; });
    const int n = std::min((int)v.size(), MAXCAL);
    /* the straight line through all points (least squares): octaves against digital value */
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (int i = 0; i < n; ++i) {
        double x = v[(size_t)i].d, y = std::log2(v[(size_t)i].hz / 440.0);
        sx += x, sy += y, sxx += x * x, sxy += x * y;
    }
    double den = n * sxx - sx * sx;
    if (std::fabs(den) < 1e-12) {
        fail("The measured points do not make a line. Try again.");
        return;
    }
    double b = (n * sxy - sx * sy) / den, a = (sy - b * sx) / n;
    CalTable t;
    t.n = n;
    t.slope = (float)b;
    t.icpt = (float)a;
    for (int i = 0; i < n; ++i) {
        t.d[i] = v[(size_t)i].d;
        t.oct[i] = (float)std::log2(v[(size_t)i].hz / 440.0);
        t.errCents[i] = (float)((t.oct[i] - (a + b * t.d[i])) * 1200.0);
        t.maxErr = std::max(t.maxErr, std::fabs(t.errCents[i]));
    }
    for (int i = 0; i + 1 < n; ++i)
        if (!(t.oct[i + 1] > t.oct[i])) {
            fail("Two steps gave the same pitch. Try again.");
            return;
        }
    t.valid = true;
    table = t;
    st = DONE;
    char m[160];
    std::snprintf(m, sizeof m, "Calibrated: %.2f V full scale, %d points, the VCO tracks within %.1f cents.", t.fullScale(), n, t.maxErr);
    msg = m;
}
} // namespace volt
