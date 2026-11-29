/*
 * LPC Voice Lab - Alpha 0.6.0 Advanced Tuning offline checks (JUCE-free).
 *
 *   - Each engine ignores the other engine's tuning (bit-identical).
 *   - TalkBox envelope controls act, stay stable, and Shift keeps pitch.
 *   - LPC Response slows how fast the model follows a vowel change; LPC
 *     Smoothing only reshapes transitions within one frame (distinct).
 *   - Extreme and random Response / Smoothing settings stay stable.
 *
 * Default TalkBox and NuVo against 0.5.4 / 0.5.3 are checked against those
 * builds themselves (see the release report).
 */

#include "VoiceEngine.h"

#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace
{
constexpr double pi = 3.141592653589793;
using Samples = std::vector<float>;
using Mode = lpc::VoiceMode;
using Params = mdatb::TalkBoxCore::Params;
int failures = 0;

void check (bool ok, const std::string& what, const std::string& detail = {})
{
    std::printf ("%-58s %s   %s\n", what.c_str(), ok ? "ok" : "FAIL", detail.c_str());
    if (! ok) ++failures;
}

struct Material { Samples voice, carrier; };

// Glottal pulses through three resonators. Vowel OOH until `switchAt`
// seconds, then EEE (F2 jumps 800 -> 2300 Hz). Silence for the last 15%.
Material makeVowelStep (int rate, double seconds, double switchAt)
{
    const int n = (int) (rate * seconds);
    Material m { Samples ((size_t) n), Samples ((size_t) n) };
    double phase = 0.0, carrier = 0.0;
    double y1[3] {}, y2[3] {};
    for (int i = 0; i < n; ++i)
    {
        const double t = (double) i / rate;
        const bool late = t >= switchAt;
        const double f[3] = { late ? 280.0 : 320.0, late ? 2300.0 : 800.0, late ? 3000.0 : 2400.0 };
        phase += 130.0 / rate;
        double pulse = 0.0;
        if (phase >= 1.0) { phase -= 1.0; pulse = 1.0; }
        double v = 0.0;
        for (int k = 0; k < 3; ++k)
        {
            const double r = std::exp (-pi * 100.0 / rate);
            const double o = pulse + 2 * r * std::cos (2 * pi * f[k] / rate) * y1[k] - r * r * y2[k];
            y2[k] = y1[k]; y1[k] = o;
            v += o * (1.0 - r);
        }
        const bool silent = t >= 0.85 * seconds;
        m.voice[(size_t) i] = silent ? 0.0f : (float) (2.0 * v);
        carrier += 110.0 / rate;
        if (carrier >= 1.0) carrier -= 1.0;
        m.carrier[(size_t) i] = silent ? 0.0f : (float) (0.4 * (2.0 * carrier - 1.0));
    }
    return m;
}

Samples render (int rate, const Material& m, Mode mode, const Params& p)
{
    lpc::VoiceEngine engine;
    engine.setMode (mode);
    engine.prepare (rate);
    const int n = (int) m.voice.size(), block = 256;
    Samples l ((size_t) n), r ((size_t) n);
    for (int off = 0; off < n; off += block)
    {
        engine.setParams (p);
        const int count = std::min (block, n - off);
        engine.process (m.voice.data() + off, m.carrier.data() + off, l.data() + off, r.data() + off, count);
    }
    return l;
}

double rmsDb (const Samples& x, int a, int b)
{
    double s = 0.0;
    for (int i = a; i < b; ++i) s += (double) x[(size_t) i] * x[(size_t) i];
    return 10.0 * std::log10 (s / std::max (1, b - a) + 1.0e-30);
}

// Share of energy above 1.5 kHz in 5 ms windows (second-order highpass).
std::vector<double> brightnessTrack (const Samples& x, int rate)
{
    const double w = 2 * pi * 1500.0 / rate, alpha = std::sin (w) / (2 * 0.7071), c = std::cos (w);
    const double a0 = 1 + alpha;
    const double b0 = (1 + c) / 2 / a0, b1 = -(1 + c) / a0, b2 = b0, a1 = -2 * c / a0, a2 = (1 - alpha) / a0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    const int win = rate / 200;
    std::vector<double> track;
    double hi = 0, all = 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double y = b0 * x[i] + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x[i]; y2 = y1; y1 = y;
        hi += y * y; all += (double) x[i] * x[i];
        if ((int) (i % (size_t) win) == win - 1) { track.push_back (hi / (all + 1e-30)); hi = all = 0; }
    }
    return track;
}

// Milliseconds after `switchAt` until the brightness track first reaches 90%
// of its way from the pre-switch to the late steady value.
double settleMs (const Samples& x, int rate, double switchAt)
{
    const auto t = brightnessTrack (x, rate);
    const auto avg = [&] (double s, double e)
    {
        double sum = 0; int n = 0;
        for (int i = (int) (s * 200); i < (int) (e * 200); ++i) { sum += t[(size_t) i]; ++n; }
        return sum / std::max (1, n);
    };
    const double before = avg (switchAt - 0.15, switchAt - 0.02), after = avg (switchAt + 0.45, switchAt + 0.6);
    for (int i = (int) (switchAt * 200); i < (int) t.size(); ++i)
        if (std::abs (t[(size_t) i] - before) >= 0.9 * std::abs (after - before)) return (i - switchAt * 200) * 5.0;
    return 1e9;
}

struct Fields
{
    const char* name;
    Mode mode;
    float Params::* width; float Params::* nasal; float Params::* tilt; float Params::* shift;
    float Params::* resonance; float Params::* presence; float Params::* response; float Params::* smoothing;
};
const Fields talkBoxFields { "talkbox", Mode::talkBox, &Params::tbWidth, &Params::tbNasalDb, &Params::tbTiltDbOct,
    &Params::tbShiftSemis, &Params::tbResonance, &Params::tbPresenceDb, &Params::tbResponse, &Params::tbSmoothing };
const Fields nuVoFields { "nuvo", Mode::nuVo, &Params::nuVoWidth, &Params::nuVoNasalDb, &Params::nuVoTiltDbOct,
    &Params::nuVoShiftSemis, &Params::nuVoResonance, &Params::nuVoPresenceDb, &Params::nuVoResponse, &Params::nuVoSmoothing };

Params base()
{
    Params p;
    p.wet = 0.5f;
    return p;
}

void extreme (Params& p, const Fields& f, bool low)
{
    p.*(f.width) = low ? 0.0f : 1.0f; p.*(f.nasal) = -12.0f; p.*(f.tilt) = low ? -6.0f : 6.0f;
    p.*(f.shift) = low ? -6.0f : 6.0f; p.*(f.resonance) = low ? 0.0f : 1.0f;
    p.*(f.presence) = low ? -12.0f : 12.0f; p.*(f.response) = low ? 0.0f : 0.3f; p.*(f.smoothing) = 1.0f;
}

void enginesIgnoreEachOther()
{
    bool ok = true;
    for (int rate : { 44100, 48000, 96000 })
    {
        const auto m = makeVowelStep (rate, 0.8, 0.4);
        Params a = base(), b = base();
        extreme (b, nuVoFields, true);
        ok = ok && render (rate, m, Mode::talkBox, a) == render (rate, m, Mode::talkBox, b);
        b = base();
        extreme (b, talkBoxFields, false);
        ok = ok && render (rate, m, Mode::nuVo, a) == render (rate, m, Mode::nuVo, b);
    }
    check (ok, "each engine ignores the other engine's tuning", "bit-identical, 3 rates");
}

void talkBoxControlsAct()
{
    std::string detail;
    bool ok = true;
    for (int rate : { 44100, 48000, 96000 })
    {
        const auto m = makeVowelStep (rate, 0.8, 0.4);
        const auto ref = render (rate, m, Mode::talkBox, base());
        const int a = (int) (0.05 * rate), b = (int) (0.65 * rate);
        double worst = 1e9;
        const char* weakest = "";
        struct Case { const char* name; float Params::* f; float v; };
        const Case cases[] { { "width0", &Params::tbWidth, 0.0f }, { "width100", &Params::tbWidth, 1.0f },
            { "nasal", &Params::tbNasalDb, -12.0f }, { "tilt+", &Params::tbTiltDbOct, 6.0f },
            { "tilt-", &Params::tbTiltDbOct, -6.0f }, { "shift+", &Params::tbShiftSemis, 6.0f },
            { "shift-", &Params::tbShiftSemis, -6.0f }, { "res0", &Params::tbResonance, 0.0f },
            { "res100", &Params::tbResonance, 1.0f }, { "pres+", &Params::tbPresenceDb, 12.0f },
            { "pres-", &Params::tbPresenceDb, -12.0f }, { "response0", &Params::tbResponse, 0.0f },
            { "smooth100", &Params::tbSmoothing, 1.0f } };
        for (const auto& c : cases)
        {
            Params q = base();
            q.*(c.f) = c.v;
            const auto out = render (rate, m, Mode::talkBox, q);
            Samples d (out.size());
            for (size_t i = 0; i < out.size(); ++i) d[i] = out[i] - ref[i];
            const double change = rmsDb (d, a, b) - rmsDb (ref, a, b);
            if (change < worst) { worst = change; weakest = c.name; }
        }
        ok = ok && worst > -30.0;
        char buf[64];
        std::snprintf (buf, sizeof buf, "%s%d: %s %.1f dB", detail.empty() ? "" : ", ", rate, weakest, worst);
        detail += buf;
    }
    check (ok, "every TalkBox tuning control changes TalkBox", "weakest " + detail);
}

void extremesStable (const Fields& f)
{
    std::mt19937 rng (17);
    std::uniform_real_distribution<float> u (0.0f, 1.0f);
    int cases = 0, bad = 0;
    double worstPeak = 0, worstTail = -400, worstLevel = -400;
    for (int rate : { 44100, 48000, 96000 })
    {
        const auto m = makeVowelStep (rate, 1.2, 0.5);
        const double ref = rmsDb (render (rate, m, f.mode, base()), (int) (0.1 * rate), (int) (0.9 * rate));
        for (bool high : { false, true })
            for (int k = 0; k < 12; ++k)
            {
                Params q = base();
                q.orderHigh = high;
                q.quality = k % 3 == 0 ? 0.0f : 1.0f;
                if (k < 2) extreme (q, f, k == 0);
                else
                {
                    q.*(f.width) = u (rng); q.*(f.nasal) = -12.0f * u (rng); q.*(f.tilt) = 12.0f * u (rng) - 6.0f;
                    q.*(f.shift) = 12.0f * u (rng) - 6.0f; q.*(f.resonance) = u (rng);
                    q.*(f.presence) = 24.0f * u (rng) - 12.0f; q.*(f.response) = u (rng); q.*(f.smoothing) = u (rng);
                }
                ++cases;
                const auto out = render (rate, m, f.mode, q);
                bool finite = true;
                double peak = 0;
                for (float x : out) { finite = finite && std::isfinite (x); peak = std::max (peak, (double) std::abs (x)); }
                const int n = (int) out.size();
                const double tail = rmsDb (out, n - (int) (0.05 * rate), n);
                const double level = rmsDb (out, (int) (0.1 * rate), (int) (0.9 * rate)) - ref;
                worstPeak = std::max (worstPeak, peak);
                worstTail = std::max (worstTail, tail);
                worstLevel = std::max (worstLevel, std::abs (level));
                if (! finite || tail > -80.0 || std::abs (level) > 12.0) ++bad;
            }
    }
    char buf[200];
    std::snprintf (buf, sizeof buf, "%d cases, peak %.3f, silence tail %.1f dBFS, level vs default within %.1f dB",
                   cases, worstPeak, worstTail, worstLevel);
    check (bad == 0, std::string (f.name) + ": extreme and random tuning stays stable", buf);
}

void talkBoxShiftKeepsPitch()
{
    const int rate = 48000;
    const auto m = makeVowelStep (rate, 0.8, 0.4);
    double f0[3] {}, bright[3] {};
    int idx = 0;
    for (float shift : { -6.0f, 0.0f, 6.0f })
    {
        Params q = base();
        q.tbShiftSemis = shift;
        const auto out = render (rate, m, Mode::talkBox, q);
        const int a = (int) (0.1 * rate);
        double best = -1, lagBest = 0;
        for (int lag = rate / 400; lag <= rate / 60; ++lag)
        {
            double c = 0, e0 = 0, e1 = 0;
            for (int i = a; i < a + rate / 5; ++i)
            {
                c += (double) out[(size_t) i] * out[(size_t) (i + lag)];
                e0 += (double) out[(size_t) i] * out[(size_t) i];
                e1 += (double) out[(size_t) (i + lag)] * out[(size_t) (i + lag)];
            }
            const double v = c / std::sqrt (e0 * e1 + 1e-30);
            if (v > best + 1e-9) { best = v; lagBest = lag; }
        }
        f0[idx] = rate / lagBest;
        const auto t = brightnessTrack (out, rate);
        double s = 0; for (int i = 20; i < 70; ++i) s += t[(size_t) i];
        bright[idx++] = s / 50.0;
    }
    char buf[160];
    std::snprintf (buf, sizeof buf, "f0 %.1f / %.1f / %.1f Hz, energy above 1.5 kHz %.3f / %.3f / %.3f",
                   f0[0], f0[1], f0[2], bright[0], bright[1], bright[2]);
    bool ok = bright[0] < bright[1] && bright[2] > bright[1];
    for (double f : f0) ok = ok && std::abs (f - 110.0) < 1.5;
    check (ok, "TalkBox Formant Shift moves resonances, keeps carrier pitch", buf);
}

// How long after a vowel change a setting's output stays far from the default
// output: ms until the 20 ms difference level is back within 3 dB of its
// steady pre-change level (or below -12 dB) for good, within 600 ms.
double lagMs (const Samples& out, const Samples& ref, int rate, double switchAt)
{
    const int w = rate / 50;
    const auto rel = [&] (int a)
    {
        double d = 0, r = 0;
        for (int i = a; i < a + w; ++i)
        {
            const double e = (double) out[(size_t) i] - ref[(size_t) i];
            d += e * e; r += (double) ref[(size_t) i] * ref[(size_t) i];
        }
        return 10.0 * std::log10 ((d + 1e-30) / (r + 1e-30));
    };
    double steady = 0; int n = 0;
    for (int a = (int) ((switchAt - 0.25) * rate); a < (int) ((switchAt - 0.03) * rate); a += w) { steady += rel (a); ++n; }
    const double limit = std::max (steady / n + 3.0, -12.0);
    const int sw = (int) (switchAt * rate), end = (int) ((switchAt + 0.6) * rate);
    int last = sw;   // start of the last window still above the limit
    for (int a = sw; a + w <= end; a += w / 4)
        if (rel (a) > limit) last = a + w;
    return (last - sw) * 1000.0 / rate;
}

void responseAndSmoothingDistinct (const Fields& f)
{
    const int rate = 48000;
    const double at = 0.4;
    const auto m = makeVowelStep (rate, 1.2, at);
    const auto ref = render (rate, m, f.mode, base());
    Params slow = base(); slow.*(f.response) = 0.0f;
    Params mid = base();  mid.*(f.response) = 0.5f;
    Params glide = base(); glide.*(f.smoothing) = 1.0f;
    const auto outSlow = render (rate, m, f.mode, slow), outMid = render (rate, m, f.mode, mid);
    const auto outGlide = render (rate, m, f.mode, glide);
    const double tRef = 0.0, tSlow = lagMs (outSlow, ref, rate, at);
    const double tMid = lagMs (outMid, ref, rate, at), tGlide = lagMs (outGlide, ref, rate, at);
    Samples d (ref.size());
    for (size_t i = 0; i < ref.size(); ++i) d[i] = outGlide[i] - ref[i];
    const double glideChange = rmsDb (d, (int) (0.1 * rate), (int) (0.9 * rate)) - rmsDb (ref, (int) (0.1 * rate), (int) (0.9 * rate));
    char buf[200];
    std::snprintf (buf, sizeof buf, "lag behind default after a vowel change: response 50%% %.0f ms, 0%% %.0f ms; smoothing 100%% %.0f ms (changes output %.1f dB)",
                   tMid, tSlow, tGlide, glideChange);
    (void) tRef;
    const bool ok = tSlow > 150.0 && tMid > 30.0 && tMid < tSlow && tGlide <= 120.0 && tGlide < 0.5 * tSlow && glideChange > -40.0;
    check (ok, std::string (f.name) + ": LPC Response slows adaptation, Smoothing does not", buf);
}
} // namespace

int main()
{
    std::printf ("LPC Voice Lab - Alpha 0.6.0 Advanced Tuning test\n\n");
    enginesIgnoreEachOther();
    talkBoxControlsAct();
    talkBoxShiftKeepsPitch();
    extremesStable (talkBoxFields);
    extremesStable (nuVoFields);
    responseAndSmoothingDistinct (talkBoxFields);
    responseAndSmoothingDistinct (nuVoFields);
    std::printf ("\n%s\n", failures == 0 ? "all checks passed" : "FAILURES PRESENT");
    return failures == 0 ? 0 : 1;
}
