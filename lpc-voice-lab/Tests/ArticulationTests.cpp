/*
 * LPC Voice Lab - Alpha 0.6.1 Articulation Lab offline checks (JUCE-free).
 *
 * Speech-like test material is built from glottal pulses and formant
 * resonators: rhotic R against plain vowels, tongue trills (jittered 20-32 Hz
 * interruptions) against sustained vowels with vibrato or background noise,
 * B / P / T bursts, and S / SH fricatives. Every check runs on both engines;
 * the main ones at 44.1, 48 and 96 kHz. Default TalkBox and NuVo against
 * 0.6.0 are checked on the plugin binaries themselves (see the report).
 */

#include "TalkBoxCore.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <string>
#include <vector>

namespace
{
constexpr double pi = 3.141592653589793;
using Samples = std::vector<float>;
using Core = mdatb::TalkBoxCore;
using Art = mdatb::ArticulationParams;
int failures = 0;

void check (bool ok, const std::string& what, const std::string& detail = {})
{
    std::printf ("%-62s %s   %s\n", what.c_str(), ok ? "ok" : "FAIL", detail.c_str());
    if (! ok) ++failures;
}
std::string fmt (const char* f, double a, double b = 0, double c = 0)
{
    char s[160]; std::snprintf (s, sizeof s, f, a, b, c); return s;
}

struct Formants { double f[4], bw[4]; };
const Formants kAh  { { 730, 1090, 2440, 3400 }, { 90, 110, 160, 250 } };
const Formants kEe  { { 270, 2290, 3010, 3600 }, { 60, 100, 150, 250 } };
const Formants kOoh { { 300, 870, 2240, 3300 }, { 60, 90, 150, 250 } };
const Formants kEr  { { 490, 1350, 1690, 3300 }, { 80, 100, 120, 250 } };   // English R / "er"

// Glottal pulse train (with 1% jitter and optional vibrato) through four
// two-pole resonators, scaled to `peak`.
Samples vowel (int rate, double seconds, double f0, const Formants& fm, double peak = 0.5,
               double vibratoHz = 0.0, unsigned seed = 3)
{
    std::mt19937 rng (seed);
    std::normal_distribution<double> jitter (0.0, 0.01);
    const size_t n = (size_t) (seconds * rate);
    Samples out (n);
    double phase = 0, y1[4] {}, y2[4] {}, period = 1.0;
    for (size_t i = 0; i < n; ++i)
    {
        const double t = (double) i / rate;
        const double f = f0 * (1.0 + (vibratoHz > 0 ? 0.03 * std::sin (2 * pi * vibratoHz * t) : 0.0));
        phase += f / rate;
        double x = 0.0;
        if (phase >= period) { phase -= period; period = 1.0 + jitter (rng); x = 1.0; }
        for (int k = 0; k < 4; ++k)
        {
            const double r = std::exp (-pi * fm.bw[k] / rate), c = 2 * r * std::cos (2 * pi * fm.f[k] / rate);
            const double y = (1 - r) * x + c * y1[k] - r * r * y2[k];
            y2[k] = y1[k]; y1[k] = y; x = y;
        }
        out[i] = (float) x;
    }
    double m = 1e-12; for (float v : out) m = std::max (m, (double) std::abs (v));
    for (float& v : out) v = (float) (v * peak / m);
    const size_t fade = std::min (n / 2, (size_t) (0.008 * rate));   // no clicks at segment joins
    for (size_t i = 0; i < fade; ++i) { const float g = (float) i / (float) fade; out[i] *= g; out[n - 1 - i] *= g; }
    return out;
}

Samples saw (int rate, size_t n, double hz, double level = 0.3)
{
    Samples out (n); double ph = 0;
    for (size_t i = 0; i < n; ++i) { ph += hz / rate; if (ph >= 1) ph -= 1; out[i] = (float) (level * (2 * ph - 1)); }
    return out;
}

Samples noise (size_t n, double level, unsigned seed)
{
    std::mt19937 rng (seed); std::normal_distribution<double> d (0.0, level);
    Samples out (n); for (auto& v : out) v = (float) d (rng); return out;
}

Samples filtered (Samples x, int type, double hz, double q, int rate, int passes = 2)
{
    for (int p = 0; p < passes; ++p)
    {
        mdatb::ArtBiquad b; b.design (type, (float) hz, (float) q, (float) rate);
        for (auto& v : x) v = b.process (v);
    }
    return x;
}

void append (Samples& a, const Samples& b) { a.insert (a.end(), b.begin(), b.end()); }
void blend (Samples& a, const Samples& b, size_t overlap)   // continuous speech, no gap
{
    overlap = std::min ({ overlap, a.size(), b.size() });
    const size_t at = a.size() - overlap;
    for (size_t i = 0; i < overlap; ++i) a[at + i] += b[i];
    a.insert (a.end(), b.begin() + (long) overlap, b.end());
}
Samples silence (int rate, double s) { return Samples ((size_t) (s * rate), 0.0f); }

// Tongue trill: a vowel interrupted at a jittered 20-32 Hz rate.
Samples trill (int rate, double seconds, double f0, double rateHz, unsigned seed = 9)
{
    auto v = vowel (rate, seconds, f0, kEr, 0.5, 0.0, seed);
    std::mt19937 rng (seed); std::uniform_real_distribution<double> j (-0.1, 0.1);
    double ph = 0, hz = rateHz;
    for (size_t i = 0; i < v.size(); ++i)
    {
        ph += hz / rate;
        if (ph >= 1) { ph -= 1; hz = rateHz * (1 + j (rng)); }
        const double closed = ph > 0.55 ? 0.5 - 0.5 * std::cos (2 * pi * (ph - 0.55) / 0.45) : 0.0;
        v[i] = (float) (v[i] * (1.0 - 0.94 * closed));
    }
    return v;
}

struct Result { Samples out; std::vector<float> trillConf, plosiveEnv, trillGain, modDb; float rhotic = 0; };

Result run (bool nuVo, int rate, const Samples& voice, const Art& art, bool unvoiced = true,
            const Samples* carrierIn = nullptr, int block = 64,
            const std::function<void (int, Core::Params&)>& automate = {})
{
    Core core (nuVo ? Core::Profile::nuVo : Core::Profile::talkBox);
    core.useFixedLookahead (true);
    core.prepare (rate);
    Core::Params p;
    p.wet = 1.0f; p.quality = 1.0f; p.unvoiced = unvoiced; p.fricativeGainDb = -3.0f;
    (nuVo ? p.nuVoArt : p.tbArt) = art;
    core.setParams (p);
    const Samples car = carrierIn ? *carrierIn : saw (rate, voice.size(), 110.0);
    Result r; r.out.resize (voice.size()); Samples right (voice.size());
    for (size_t off = 0, b = 0; off < voice.size(); off += (size_t) block, ++b)
    {
        if (automate) { automate ((int) b, p); core.setParams (p); }
        const int len = (int) std::min ((size_t) block, voice.size() - off);
        core.process (voice.data() + off, car.data() + off, r.out.data() + off, right.data() + off, len);
        r.trillConf.push_back (core.articulation().trillConfidence());
        r.plosiveEnv.push_back (core.articulation().plosiveEnvelope());
        r.trillGain.push_back (core.articulation().trillGainNow());
        r.modDb.push_back (core.articulation().alignedModDb());
        r.rhotic = std::max (r.rhotic, core.rhoticLikelihood());
    }
    return r;
}

double rmsDb (const Samples& x, size_t a = 0, size_t b = 0)
{
    if (b == 0 || b > x.size()) b = x.size();
    double s = 0; for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i];
    return 10 * std::log10 (s / std::max<size_t> (1, b - a) + 1e-20);
}
double peakDb (const Samples& x)
{
    double m = 1e-12; for (float v : x) m = std::max (m, (double) std::abs (v)); return 20 * std::log10 (m);
}
double diffDb (const Samples& a, const Samples& b, size_t from = 0)
{
    Samples d (a.size()); for (size_t i = 0; i < a.size(); ++i) d[i] = a[i] - b[i];
    return rmsDb (d, from) - rmsDb (a, from);
}

// Depth (dB rms) of the 15-40 Hz modulation of a signal's level, and its
// correlation with another signal's modulation.
Samples modulation (const Samples& x, int rate)
{
    Samples e (x.size()); for (size_t i = 0; i < x.size(); ++i) e[i] = x[i] * x[i];
    e = filtered (e, 0, 60, 0.7071, rate);
    const int dec = rate / 1000;
    Samples l; for (size_t i = 0; i < e.size(); i += (size_t) dec) l.push_back ((float) (10 * std::log10 (std::max (e[i], 1e-12f))));
    return filtered (l, 2, 25, 0.9, 1000, 1);
}
double modDepth (const Samples& m, size_t from) { double s = 0; for (size_t i = from; i < m.size(); ++i) s += m[i] * m[i]; return std::sqrt (s / (m.size() - from)); }
double correlation (const Samples& a, const Samples& b, size_t from)
{
    double ab = 0, aa = 0, bb = 0;
    for (size_t i = from; i < std::min (a.size(), b.size()); ++i) { ab += a[i] * b[i]; aa += a[i] * a[i]; bb += b[i] * b[i]; }
    return ab / std::sqrt (aa * bb + 1e-20);
}

int countTriggers (const std::vector<float>& env)
{
    int n = 0; bool up = false;
    for (float e : env) { if (! up && e > 0.5f) { ++n; up = true; } else if (e < 0.1f) up = false; }
    return n;
}

const char* engineName (bool nuVo) { return nuVo ? "NuVo" : "TalkBox"; }

//==============================================================================
void neutralControlsAreInert()
{
    // Colour, Blend, Decay and Trill Sensitivity only shape effects that are
    // off: on their own they must not change a single sample.
    for (const bool nv : { false, true })
    {
        const int rate = 48000;
        Samples v = vowel (rate, 0.4, 120, kAh); append (v, filtered (noise ((size_t) (0.2 * rate), 0.05, 4), 1, 4500, 0.7071, rate));
        Art a; a.noiseColour = 0.9f; a.noiseBlend = 0.1f; a.plosiveDecayMs = 90.0f; a.trillSensitivity = 1.0f;
        check (run (nv, rate, v, Art {}).out == run (nv, rate, v, a).out,
               std::string (engineName (nv)) + ": secondary controls alone are bit-identical");
    }
}

void rResonance()
{
    for (const bool nv : { false, true })
        for (const int rate : { 44100, 48000, 96000 })
        {
            Art on; on.rResonance = 1.0f;
            const auto r = vowel (rate, 0.6, 120, kEr);
            const auto rOff = run (nv, rate, r, Art {}, false), rOn = run (nv, rate, r, on, false);
            double plainDiff = -300; float plainScore = 0;
            for (const auto* f : { &kAh, &kEe, &kOoh })
            {
                const auto v = vowel (rate, 0.6, 120, *f);
                const auto off = run (nv, rate, v, Art {}, false), act = run (nv, rate, v, on, false);
                plainDiff = std::max (plainDiff, off.out == act.out ? -300.0 : diffDb (off.out, act.out, (size_t) (0.1 * rate)));
                plainScore = std::max (plainScore, act.rhotic);
            }
            const double rDiff = diffDb (rOff.out, rOn.out, (size_t) (0.1 * rate));
            check (rOn.rhotic > 0.6f && rDiff > -14.0 && plainDiff < -40.0 && plainScore < 0.2f,
                   std::string (engineName (nv)) + " " + std::to_string (rate) + ": R Resonance acts on R only",
                   fmt ("R: likelihood %.2f, change %.1f dB; plain vowels change %.1f dB", rOn.rhotic, rDiff, plainDiff)
                   + fmt (", likelihood %.2f", plainScore));
        }
}

void trillFollowsPerformance()
{
    for (const bool nv : { false, true })
        for (const int rate : { 44100, 48000, 96000 })
        {
            const auto t = trill (rate, 1.2, 115, 26);
            Art d1; d1.trillDepth = 1.0f; Art d2; d2.trillDepth = 2.0f;
            const auto off = run (nv, rate, t, Art {}), on1 = run (nv, rate, t, d1), on2 = run (nv, rate, t, d2);
            const size_t from = 300;   // ms, past the detector's onset
            const auto mIn = modulation (t, rate);
            const double depthOff = modDepth (modulation (off.out, rate), from);
            const auto m1 = modulation (on1.out, rate);
            const double depth1 = modDepth (m1, from), depth2 = modDepth (modulation (on2.out, rate), from);
            // The output modulation must line up with the voice's, 25 ms later (lookahead).
            Samples shifted (mIn.size(), 0.0f);
            const size_t lag = 25;
            for (size_t i = lag; i < mIn.size(); ++i) shifted[i] = mIn[i - lag];
            const double corr = correlation (shifted, m1, from);
            float conf = 0; for (size_t i = on1.trillConf.size() / 3; i < on1.trillConf.size(); ++i) conf += on1.trillConf[i] / (on1.trillConf.size() - on1.trillConf.size() / 3);
            check (conf > 0.7f && depth1 > depthOff + 2.0 && depth2 > depth1 + 2.0 && corr > 0.6,
                   std::string (engineName (nv)) + " " + std::to_string (rate) + ": rolled R re-imposes the actual trill",
                   fmt ("15-40 Hz depth off %.1f / 100%% %.1f / ", depthOff, depth1, 0) + fmt ("200%% %.1f dB, corr %.2f, conf %.2f", depth2, corr, conf));
        }
}

void trillRejectsVowelsVibratoNoise()
{
    for (const bool nv : { false, true })
    {
        const int rate = 48000;
        Art a; a.trillDepth = 2.0f; a.trillSensitivity = 1.0f;   // most sensitive, most exaggerated
        float worst = 0; double worstChange = -300;
        for (int c = 0; c < 4; ++c)
        {
            Samples v = c == 0 ? vowel (rate, 1.2, 110, kAh)
                      : c == 1 ? vowel (rate, 1.2, 220, kEe, 0.5, 5.5)          // sung vibrato
                      : c == 2 ? vowel (rate, 1.2, 98, kOoh, 0.05)              // quiet
                               : vowel (rate, 1.2, 140, kEr);
            if (c == 2) { const auto n = noise (v.size(), 0.01, 5); for (size_t i = 0; i < v.size(); ++i) v[i] += n[i]; }
            const auto off = run (nv, rate, v, Art {}), on = run (nv, rate, v, a);
            float w = 0; for (size_t i = 8; i < on.trillConf.size(); ++i) w = std::max (w, on.trillConf[i]);
            worst = std::max (worst, w);
            worstChange = std::max (worstChange, diffDb (off.out, on.out, (size_t) (0.2 * rate)));
        }
        Samples hum = noise ((size_t) (1.2 * rate), 0.02, 8);   // background noise alone
        const auto n = run (nv, rate, hum, a);
        for (float c : n.trillConf) worst = std::max (worst, c);
        check (worst < 0.25f && worstChange < -20.0,
               std::string (engineName (nv)) + ": no false trill on vowels, vibrato, R, quiet or noise",
               fmt ("worst confidence %.2f, worst change %.1f dB", worst, worstChange));
    }
}

Samples plosiveSyllables (int rate, bool voiced, double hpHz, unsigned seed)
{
    Samples s;
    for (int rep = 0; rep < 4; ++rep)
    {
        append (s, silence (rate, 0.12));
        if (voiced) append (s, filtered (vowel (rate, 0.05, 110, kOoh, 0.03, 0, seed + rep), 0, 300, 0.7071, rate));
        auto burst = filtered (noise ((size_t) (0.006 * rate), voiced ? 0.12 : 0.25, seed + 10 * rep), 1, hpHz, 0.7071, rate);
        for (size_t i = 0; i < burst.size(); ++i) burst[i] *= (float) std::exp (-(double) i / (0.002 * rate));
        append (s, burst);
        if (! voiced) append (s, filtered (noise ((size_t) (0.03 * rate), 0.02, seed + rep), 1, 1500, 0.7071, rate));
        append (s, vowel (rate, 0.25, 115, kAh, 0.5, 0, seed + rep));
    }
    return s;
}

void plosives()
{
    for (const bool nv : { false, true })
        for (const int rate : { 44100, 48000, 96000 })
        {
            Art a; a.plosivePunch = 2.0f; a.plosiveBody = 1.0f; a.plosiveSnap = 1.0f;
            int triggers[3]; double gain[3], peakRise = -100;
            const double hp[3] { 500, 1500, 3000 };   // B, P, T-like burst spectra
            for (int c = 0; c < 3; ++c)
            {
                const auto s = plosiveSyllables (rate, c == 0, hp[c], 20 + c);
                const auto off = run (nv, rate, s, Art {}), on = run (nv, rate, s, a);
                triggers[c] = countTriggers (on.plosiveEnv);
                // Energy in the 40 ms after each burst (output is 25 ms late).
                double eOn = 0, eOff = 0;
                const size_t len = s.size() / 4, lookahead = (size_t) (0.025 * rate);
                for (int rep = 0; rep < 4; ++rep)
                {
                    const size_t at = rep * len + (size_t) ((c == 0 ? 0.17 : 0.12) * rate) + lookahead;
                    for (size_t i = at; i < std::min (s.size(), at + (size_t) (0.04 * rate)); ++i)
                    { eOn += (double) on.out[i] * on.out[i]; eOff += (double) off.out[i] * off.out[i]; }
                }
                gain[c] = 10 * std::log10 ((eOn + 1e-20) / (eOff + 1e-20));
                peakRise = std::max (peakRise, peakDb (on.out) - peakDb (off.out));
            }
            check (triggers[0] == 4 && triggers[1] == 4 && triggers[2] == 4 && gain[0] > 3 && gain[1] > 3 && gain[2] > 3
                       && peakRise < 9.0,
                   std::string (engineName (nv)) + " " + std::to_string (rate) + ": B / P / T bursts detected and lifted",
                   fmt ("triggers %.0f/%.0f/", triggers[0], triggers[1]) + fmt ("%.0f, burst energy +%.1f / ", triggers[2], gain[0])
                   + fmt ("+%.1f / +%.1f dB, ", gain[1], gain[2]) + fmt ("peak rise %.1f dB", peakRise));
        }
}

void plosivesIgnoreSustainedSpeech()
{
    for (const bool nv : { false, true })
    {
        const int rate = 48000;
        Art a; a.plosivePunch = 2.0f; a.plosiveSnap = 1.0f; a.sensitivity = 1.0f;
        Samples v = vowel (rate, 0.6, 110, kAh, 0.5, 5.5);
        blend (v, vowel (rate, 0.6, 180, kEe, 0.4), (size_t) (0.03 * rate));
        blend (v, trill (rate, 0.6, 120, 25), (size_t) (0.03 * rate));
        // Fade in at a speaking rate (a vowel onset, not a burst).
        for (size_t i = 0; i < (size_t) (0.08 * rate); ++i) v[i] *= (float) i / (0.08f * rate);
        const auto on = run (nv, rate, v, a);
        size_t first = 0; while (first < on.plosiveEnv.size() && on.plosiveEnv[first] <= 0.5f) ++first;
        check (countTriggers (on.plosiveEnv) == 0, std::string (engineName (nv)) + ": no plosive triggers on vowels, vibrato or trill",
               fmt ("triggers %.0f (first at %.0f ms)", countTriggers (on.plosiveEnv), first * 64.0 * 1000.0 / rate));
    }
}

void fricatives()
{
    for (const bool nv : { false, true })
        for (const int rate : { 44100, 48000, 96000 })
        {
            Samples v = vowel (rate, 0.3, 120, kAh);
            const size_t sAt = v.size();
            append (v, filtered (noise ((size_t) (0.25 * rate), 0.08, 31), 1, 5000, 0.7071, rate));       // S
            append (v, vowel (rate, 0.3, 120, kAh));
            const size_t shAt = v.size();
            append (v, filtered (noise ((size_t) (0.25 * rate), 0.08, 32), 2, 2800, 1.2, rate));          // SH
            append (v, vowel (rate, 0.3, 120, kAh));
            const size_t la = (size_t) (0.025 * rate), seg = (size_t) (0.25 * rate);
            const auto region = [&] (const Samples& o, size_t at, int type, double hz)
            {
                Samples part (o.begin() + (long) (at + la + seg / 5), o.begin() + (long) (at + la + seg));
                return rmsDb (filtered (part, type, hz, type == 2 ? 1.0 : 0.7071, rate));
            };
            const auto mic = run (nv, rate, v, Art {});
            Art w; w.fricativeSource = 1; Art pk; pk.fricativeSource = 2; Art hy; hy.fricativeSource = 3;
            Art sib; sib.sibilanceDb = 12.0f; Art mid; mid.midFricativeDb = 12.0f; Art cut; cut.sibilanceDb = -12.0f;
            const auto white = run (nv, rate, v, w), pink = run (nv, rate, v, pk), hybrid = run (nv, rate, v, hy);
            const auto sOn = run (nv, rate, v, sib), mOn = run (nv, rate, v, mid), sCut = run (nv, rate, v, cut);
            const double micS = rmsDb (Samples (mic.out.begin() + (long) (sAt + la), mic.out.begin() + (long) (sAt + la + seg)));
            double worstLevel = 0;
            for (const auto* r : { &white, &pink, &hybrid })
            {
                const double l = rmsDb (Samples (r->out.begin() + (long) (sAt + la), r->out.begin() + (long) (sAt + la + seg)));
                worstLevel = std::max (worstLevel, std::abs (l - micS));
            }
            // Vowels must not leak noise: compare the vowel between S and SH.
            const size_t vA = sAt + seg + la + (size_t) (0.06 * rate), vB = shAt;
            Samples dv (vB - vA); for (size_t i = 0; i < dv.size(); ++i) dv[i] = white.out[vA + i] - mic.out[vA + i];
            const double leak = rmsDb (dv) - rmsDb (Samples (mic.out.begin() + (long) vA, mic.out.begin() + (long) vB));
            const double sLift = region (sOn.out, sAt, 1, 6000) - region (mic.out, sAt, 1, 6000);
            const double sDrop = region (sCut.out, sAt, 1, 6000) - region (mic.out, sAt, 1, 6000);
            const double shLift = region (mOn.out, shAt, 2, 2800) - region (mic.out, shAt, 2, 2800);
            const double sideS = region (mOn.out, sAt, 1, 7000) - region (mic.out, sAt, 1, 7000);
            check (worstLevel < 4.0 && leak < -30.0 && sLift > 6.0 && sDrop < -6.0 && shLift > 5.0 && sideS < 3.0,
                   std::string (engineName (nv)) + " " + std::to_string (rate) + ": fricative source and bands",
                   fmt ("synthetic vs mic level within %.1f dB, vowel leak %.0f dB, ", worstLevel, leak)
                   + fmt ("S %+.1f/%+.1f, SH %+.1f dB", sLift, sDrop, shLift));
        }
}

void articulationSensitivity()
{
    for (const bool nv : { false, true })
    {
        const int rate = 48000;
        Samples v = vowel (rate, 0.3, 120, kAh, 0.5);
        const size_t at = v.size();
        // A weak, breathy F: 1.2-6 kHz noise only just above the voiced band.
        auto f = filtered (noise ((size_t) (0.3 * rate), 0.0035, 41), 1, 1800, 0.7071, rate);
        const auto voice = vowel (rate, 0.3, 120, kAh, 0.006);
        for (size_t i = 0; i < f.size(); ++i) f[i] += voice[i];
        append (v, f);
        append (v, vowel (rate, 0.3, 120, kAh, 0.5));
        Art lo; lo.sensitivity = 0.0f; Art hi; hi.sensitivity = 1.0f;
        const auto rLo = run (nv, rate, v, lo), rMid = run (nv, rate, v, Art {}), rHi = run (nv, rate, v, hi);
        const size_t a = at + (size_t) (0.05 * rate), b = at + (size_t) (0.3 * rate);
        const auto hf = [&] (const Samples& o) { return rmsDb (filtered (Samples (o.begin() + (long) a, o.begin() + (long) b), 1, 4000, 0.7071, rate)); };
        check (hf (rHi.out) > hf (rMid.out) + 1.0 && hf (rMid.out) >= hf (rLo.out) - 0.5,
               std::string (engineName (nv)) + ": Articulation Sensitivity opens on weak fricatives",
               fmt ("high band 0%% %.1f / 50%% %.1f / 100%% %.1f dB", hf (rLo.out), hf (rMid.out), hf (rHi.out)));
    }
}

void extremesAndAutomation()
{
    for (const bool nv : { false, true })
    {
        bool finite = true; double worstPeak = -300, neutralPeak = -300; int cases = 0;
        std::mt19937 rng (77); std::uniform_real_distribution<float> u (0.0f, 1.0f);
        for (const int rate : { 44100, 48000, 96000 })
        {
            Samples v = plosiveSyllables (rate, false, 1500, 3); append (v, trill (rate, 0.6, 120, 28));
            append (v, filtered (noise ((size_t) (0.3 * rate), 0.3, 6), 1, 3000, 0.7071, rate));
            append (v, noise ((size_t) (0.2 * rate), 1.0, 7));                     // loud noise
            append (v, Samples ((size_t) (0.1 * rate), 0.9f));                     // DC
            for (int c = 0; c < 8; ++c)
            {
                Art a;
                a.rResonance = c & 1 ? 1.0f : u (rng); a.trillDepth = 2.0f * u (rng); a.trillSensitivity = u (rng);
                a.plosivePunch = c & 2 ? 2.0f : 2.0f * u (rng); a.plosiveBody = u (rng); a.plosiveSnap = c & 4 ? 1.0f : u (rng);
                a.plosiveDecayMs = 5 + 115 * u (rng); a.fricativeSource = c % 4; a.noiseColour = u (rng); a.noiseBlend = u (rng);
                a.midFricativeDb = c & 1 ? 12.0f : -12.0f; a.sibilanceDb = c & 2 ? 12.0f : -12.0f; a.sensitivity = u (rng);
                const bool automate = c >= 4;
                const auto r = run (nv, rate, v, a, true, nullptr, 64, [&] (int b, Core::Params& p)
                {
                    if (! automate) return;
                    auto& q = nv ? p.nuVoArt : p.tbArt;
                    q.trillDepth = (b / 8) % 2 ? 2.0f : 0.0f;    // switch on and off every 8 blocks
                    q.plosivePunch = (b / 5) % 2 ? 2.0f : 0.0f;
                    q.fricativeSource = (b / 13) % 4;
                    q.rResonance = (b / 7) % 2 ? 1.0f : 0.0f;
                });
                for (float x : r.out) finite = finite && std::isfinite (x);
                worstPeak = std::max (worstPeak, peakDb (r.out));
                if (c == 0) neutralPeak = std::max (neutralPeak, peakDb (run (nv, rate, v, Art {}).out));
                ++cases;
            }
        }
        // The wet path is soft-limited at 3.0 (+tanh, at most 4.0) before Wet,
        // which is 0.5 at 100%: +6 dBFS is the ceiling 0.6.0 NuVo already had.
        check (finite && worstPeak <= 6.03 && worstPeak < neutralPeak + 6.0,
               std::string (engineName (nv)) + ": extreme and automated settings stay stable",
               fmt ("%.0f cases, worst peak %.1f dBFS (neutral %.1f dBFS)", cases, worstPeak, neutralPeak));
    }
}

void latencyUnchanged()
{
    for (const bool nv : { false, true })
        for (const int rate : { 44100, 48000, 96000 })
        {
            Core a (nv ? Core::Profile::nuVo : Core::Profile::talkBox), b (nv ? Core::Profile::nuVo : Core::Profile::talkBox);
            a.useFixedLookahead (true); b.useFixedLookahead (true); a.prepare (rate); b.prepare (rate);
            Core::Params p; p.unvoiced = true; a.setParams (p);
            auto& q = nv ? p.nuVoArt : p.tbArt; q.trillDepth = 2; q.plosivePunch = 2; q.fricativeSource = 3; q.rResonance = 1;
            b.setParams (p);
            if (a.latencySamples() != b.latencySamples() || a.wetReadySamples() != b.wetReadySamples())
            { check (false, "latency unchanged", std::to_string (rate)); return; }
        }
    check (true, "articulation adds no latency (both engines, 3 rates)");
}
} // namespace

int main()
{
    std::printf ("LPC Voice Lab - Alpha 0.6.1 Articulation checks\n\n");
    neutralControlsAreInert();
    rResonance();
    trillFollowsPerformance();
    trillRejectsVowelsVibratoNoise();
    plosives();
    plosivesIgnoreSustainedSpeech();
    fricatives();
    articulationSensitivity();
    extremesAndAutomation();
    latencyUnchanged();
    std::printf ("\n%s\n", failures == 0 ? "all checks passed" : "FAILURES PRESENT");
    return failures == 0 ? 0 : 1;
}
