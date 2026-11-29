/*
 * LPC Voice Lab - Alpha 0.5.4 NuVo tuning offline checks (JUCE-free).
 *
 *   - TalkBox ignores every NuVo tuning value (bit-identical output).
 *   - Every tuning control changes NuVo, at 44.1, 48 and 96 kHz.
 *   - Extreme and random settings stay finite, bounded and decay to silence.
 *   - Formant Shift moves resonances, not the carrier pitch.
 *   - Formant Width and Resonance act differently.
 *   - Parameter jumps are smoothed (no step in the output).
 *   - Fricative only attenuates, and only the Unvoiced passthrough.
 *
 * Neutral NuVo against Alpha 0.5.3 is checked separately, against the 0.5.3
 * build itself (see the release report).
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
    std::printf ("%-56s %s   %s\n", what.c_str(), ok ? "ok" : "FAIL", detail.c_str());
    if (! ok) ++failures;
}

struct Material { Samples voice, carrier; };

// Vowel-like voice (glottal pulses through moving formants), a noise burst
// standing in for a fricative, then silence; saw carrier at 110 Hz.
Material makeMaterial (int rate, double seconds)
{
    const int n = (int) (rate * seconds);
    Material m { Samples ((size_t) n), Samples ((size_t) n) };
    std::mt19937 rng (5);
    std::uniform_real_distribution<float> noise (-1.0f, 1.0f);
    double phase = 0.0, carrier = 0.0;
    struct Res { double y1 = 0, y2 = 0; } res[3];
    for (int i = 0; i < n; ++i)
    {
        const double t = (double) i / rate;
        const double f[3] = { 500.0 + 200.0 * std::sin (2 * pi * 1.3 * t),
                              1500.0 + 500.0 * std::sin (2 * pi * 0.9 * t), 2600.0 };
        phase += 130.0 / rate;
        double pulse = 0.0;
        if (phase >= 1.0) { phase -= 1.0; pulse = 1.0; }
        double y = 0.0;
        for (int k = 0; k < 3; ++k)
        {
            const double r = std::exp (-pi * 120.0 / rate);
            const double o = pulse + 2 * r * std::cos (2 * pi * f[k] / rate) * res[k].y1 - r * r * res[k].y2;
            res[k].y2 = res[k].y1; res[k].y1 = o;
            y += o * (1.0 - r);
        }
        float v = (float) (2.0 * y);
        const double fricStart = 0.55 * seconds, fricEnd = 0.65 * seconds, silence = 0.85 * seconds;
        if (t >= fricStart && t < fricEnd) v = 0.12f * noise (rng);
        if (t >= silence) v = 0.0f;
        m.voice[(size_t) i] = v;
        carrier += 110.0 / rate;
        if (carrier >= 1.0) carrier -= 1.0;
        m.carrier[(size_t) i] = t >= silence ? 0.0f : (float) (0.4 * (2.0 * carrier - 1.0));
    }
    return m;
}

Samples render (int rate, const Material& m, Mode mode, Params p,
                int changeAt = -1, const Params* changed = nullptr)
{
    lpc::VoiceEngine engine;
    engine.setMode (mode);
    engine.prepare (rate);
    const int n = (int) m.voice.size(), block = 256;
    Samples l ((size_t) n), r ((size_t) n);
    for (int off = 0; off < n; off += block)
    {
        engine.setParams (changed != nullptr && changeAt >= 0 && off >= changeAt ? *changed : p);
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

// Averaged magnitude spectrum in dB over [a, b), 4096-point frames, DFT on
// a sparse bin set to keep this test cheap: bins every `step` Hz.
std::vector<double> spectrumDb (const Samples& x, int rate, int a, int b, double maxHz, double step)
{
    std::vector<double> out;
    const int frame = 4096;
    for (double hz = step; hz < maxHz; hz += step)
    {
        double power = 0.0;
        int frames = 0;
        for (int start = a; start + frame <= b; start += frame / 2, ++frames)
        {
            double re = 0.0, im = 0.0;
            for (int i = 0; i < frame; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (2 * pi * i / frame);
                const double ph = 2 * pi * hz * i / rate;
                re += w * x[(size_t) (start + i)] * std::cos (ph);
                im -= w * x[(size_t) (start + i)] * std::sin (ph);
            }
            power += re * re + im * im;
        }
        out.push_back (10.0 * std::log10 (power / std::max (1, frames) + 1.0e-30));
    }
    return out;
}

Params neutral (bool high = false, float quality = 1.0f)
{
    Params p;
    p.wet = 1.0f; p.orderHigh = high; p.quality = quality;
    return p;
}

void talkBoxIgnoresTuning()
{
    bool ok = true;
    for (int rate : { 44100, 48000, 96000 })
    {
        const auto m = makeMaterial (rate, 0.8);
        Params p = neutral(), q = p;
        q.nuVoWidth = 1.0f; q.nuVoNasalDb = -12.0f; q.nuVoTiltDbOct = 6.0f; q.nuVoShiftSemis = -6.0f;
        q.nuVoResonance = 0.0f; q.nuVoPresenceDb = 12.0f; q.nuVoFricativeDb = -48.0f;
        p.unvoiced = q.unvoiced = true;
        ok = ok && render (rate, m, Mode::talkBox, p) == render (rate, m, Mode::talkBox, q);
    }
    check (ok, "TalkBox output ignores all NuVo tuning", "bit-identical, 3 rates");
}

void everyControlActs()
{
    std::string detail;
    bool ok = true;
    for (int rate : { 44100, 48000, 96000 })
    {
        const auto m = makeMaterial (rate, 0.8);
        const int a = (int) (0.1 * rate), b = (int) (0.5 * rate);
        const auto base = render (rate, m, Mode::nuVo, neutral());
        const auto changeDb = [&] (Params q)
        {
            const auto out = render (rate, m, Mode::nuVo, q);
            Samples diff (out.size());
            for (size_t i = 0; i < out.size(); ++i) diff[i] = out[i] - base[i];
            return rmsDb (diff, a, b) - rmsDb (base, a, b);
        };
        // Change relative to the neutral output, in dB; -6 dB is a clearly
        // audible difference on this material, -20 dB is a subtle one.
        struct Case { const char* name; float Params::* field; float value; };
        const Case cases[] {
            { "width0", &Params::nuVoWidth, 0.0f }, { "width100", &Params::nuVoWidth, 1.0f },
            { "nasal", &Params::nuVoNasalDb, -12.0f },
            { "tilt+", &Params::nuVoTiltDbOct, 6.0f }, { "tilt-", &Params::nuVoTiltDbOct, -6.0f },
            { "shift+", &Params::nuVoShiftSemis, 6.0f }, { "shift-", &Params::nuVoShiftSemis, -6.0f },
            { "res0", &Params::nuVoResonance, 0.0f }, { "res100", &Params::nuVoResonance, 1.0f },
            { "pres+", &Params::nuVoPresenceDb, 12.0f }, { "pres-", &Params::nuVoPresenceDb, -12.0f } };
        double worst = 1e9;
        std::string weakest;
        for (const auto& c : cases)
        {
            Params q = neutral();
            q.*(c.field) = c.value;
            const double d = changeDb (q);
            if (d < worst) { worst = d; weakest = c.name; }
            if (rate == 48000) std::printf ("    48k %-9s change %+.1f dB\n", c.name, d);
        }
        ok = ok && worst > -20.0;
        char buf[64];
        std::snprintf (buf, sizeof buf, "%s%d: %s %.1f dB", detail.empty() ? "" : ", ", rate, weakest.c_str(), worst);
        detail += buf;
    }
    check (ok, "every envelope control changes NuVo", "weakest change " + detail);
}

void extremesStayStable()
{
    std::mt19937 rng (11);
    std::uniform_real_distribution<float> u (0.0f, 1.0f);
    int cases = 0, bad = 0;
    double worstPeak = 0.0, worstTail = -400.0, worstGrowth = -400.0;
    double neutralTail = -400.0, neutralClip = 0.0, worstClip = 0.0, worstClipLowEnd = 0.0;
    // Plugin default Wet (0.5): output = 0.125 x effect; the NuVo soft limiter
    // engages above |effect| = 3, i.e. |output| = 0.375, and caps below 0.5.
    const auto clipFraction = [] (const Samples& x)
    {
        int over = 0;
        for (float v : x) over += std::abs (v) > 0.375f;
        return (double) over / (double) x.size();
    };
    for (int rate : { 44100, 48000, 96000 })
    {
        const auto m = makeMaterial (rate, 1.2);  // 180 ms of silence at the end
        {
            Params plain = neutral(); plain.wet = 0.5f;
            const auto out = render (rate, m, Mode::nuVo, plain);
            const int n = (int) out.size();
            neutralTail = std::max (neutralTail, rmsDb (out, n - (int) (0.05 * rate), n));
            neutralClip = std::max (neutralClip, clipFraction (out));
        }
        for (bool high : { false, true })
        {
            std::vector<Params> sets;
            for (int corner = 0; corner < 2; ++corner)
            {
                Params q = neutral (high);
                const bool lo = corner == 0;
                q.nuVoWidth = lo ? 0.0f : 1.0f; q.nuVoNasalDb = -12.0f;
                q.nuVoTiltDbOct = lo ? -6.0f : 6.0f; q.nuVoShiftSemis = lo ? -6.0f : 6.0f;
                q.nuVoResonance = lo ? 0.0f : 1.0f; q.nuVoPresenceDb = lo ? -12.0f : 12.0f;
                q.nuVoFricativeDb = -48.0f; q.unvoiced = true;
                sets.push_back (q);
            }
            for (int k = 0; k < 14; ++k)
            {
                Params q = neutral (high, k % 2 ? 1.0f : 0.0f);
                q.nuVoWidth = u (rng); q.nuVoNasalDb = -12.0f * u (rng);
                q.nuVoTiltDbOct = 12.0f * u (rng) - 6.0f; q.nuVoShiftSemis = 12.0f * u (rng) - 6.0f;
                q.nuVoResonance = u (rng) > 0.5f ? 1.0f : u (rng);
                q.nuVoPresenceDb = 24.0f * u (rng) - 12.0f; q.nuVoFricativeDb = -48.0f * u (rng);
                q.unvoiced = k % 3 == 0;
                q.lowEnd = k % 4 == 0 ? 1.0f : 0.0f;
                sets.push_back (q);
            }
            for (const auto& q : sets)
            {
                ++cases;
                Params atDefaultWet = q; atDefaultWet.wet = 0.5f;
                const auto out = render (rate, m, Mode::nuVo, atDefaultWet);
                // Same shared settings (Quality, Order, Low End, Unvoiced), neutral tuning.
                Params shared = neutral (high, q.quality);
                shared.wet = 0.5f; shared.unvoiced = q.unvoiced; shared.lowEnd = q.lowEnd;
                const double base = clipFraction (render (rate, m, Mode::nuVo, shared));
                neutralClip = std::max (neutralClip, base);
                const double excess = clipFraction (out) - base;
                if (q.lowEnd > 0.0f) worstClipLowEnd = std::max (worstClipLowEnd, excess);
                else worstClip = std::max (worstClip, excess);
                if (excess > 0.02)
                    std::printf ("    limiter %.1f%%  %d Hz %s q%.0f width %.2f nasal %.1f tilt %.1f shift %.1f res %.2f pres %.1f uv %d lowEnd %.0f\n",
                                 100.0 * clipFraction (out), rate, high ? "high" : "normal", q.quality, q.nuVoWidth,
                                 q.nuVoNasalDb, q.nuVoTiltDbOct, q.nuVoShiftSemis, q.nuVoResonance, q.nuVoPresenceDb,
                                 (int) q.unvoiced, q.lowEnd);
                bool finite = true;
                double peak = 0.0;
                for (float x : out) { finite = finite && std::isfinite (x); peak = std::max (peak, (double) std::abs (x)); }
                const int n = (int) out.size();
                const double tail = rmsDb (out, n - (int) (0.05 * rate), n);  // ~100 ms into silence
                const double growth = rmsDb (out, (int) (0.40 * rate), (int) (0.44 * rate))
                                    - rmsDb (out, (int) (0.10 * rate), (int) (0.14 * rate));
                worstPeak = std::max (worstPeak, peak);
                worstTail = std::max (worstTail, tail);
                worstGrowth = std::max (worstGrowth, growth);
                if (! finite || peak > 0.5 || tail > -80.0 || growth > 20.0) ++bad;
            }
        }
    }
    char buf[300];
    std::snprintf (buf, sizeof buf, "%d cases, peak %.3f (cap 0.5), extra limiter use %.2f%% (Low End 100%%: %.2f%%, reported), silence tail %.1f dBFS, growth %+.1f dB",
                   cases, worstPeak, 100.0 * worstClip, 100.0 * worstClipLowEnd, worstTail, worstGrowth);
    check (bad == 0 && worstClip <= 0.02, "extreme and random tuning stays finite and stable", buf);
}

void shiftMovesFormantsNotPitch()
{
    const int rate = 48000;
    const auto m = makeMaterial (rate, 0.8);
    const int a = (int) (0.05 * rate), b = (int) (0.53 * rate);
    double centroid[3] {}, purity[3] {}, f0[3] {};
    int index = 0;
    for (float shift : { -6.0f, 0.0f, 6.0f })
    {
        Params q = neutral();
        q.nuVoShiftSemis = shift;
        const auto out = render (rate, m, Mode::nuVo, q);
        // Harmonic bins (multiples of 110 Hz) against half-way bins.
        double onH = 0.0, offH = 0.0, wsum = 0.0, fsum = 0.0;
        const auto harm = spectrumDb (out, rate, a, b, 8000.0, 55.0);
        for (size_t i = 0; i < harm.size(); ++i)
        {
            const double power = std::pow (10.0, harm[i] / 10.0);
            if (i % 2 == 1) { onH += power; wsum += power; fsum += power * 55.0 * (double) (i + 1); }
            else offH += power;
        }
        purity[index] = 10.0 * std::log10 (onH / (offH + 1e-30));
        centroid[index] = fsum / (wsum + 1e-30);
        // Fundamental: strongest normalised autocorrelation lag, 60-400 Hz.
        double bestLag = 0.0, best = -1.0;
        for (int lag = rate / 400; lag <= rate / 60; ++lag)
        {
            double c = 0.0, e0 = 0.0, e1 = 0.0;
            for (int i = a; i < a + rate / 5; ++i)
            {
                c += (double) out[(size_t) i] * out[(size_t) (i + lag)];
                e0 += (double) out[(size_t) i] * out[(size_t) i];
                e1 += (double) out[(size_t) (i + lag)] * out[(size_t) (i + lag)];
            }
            const double v = c / std::sqrt (e0 * e1 + 1e-30);
            if (v > best + 1e-9) { best = v; bestLag = lag; }
        }
        f0[index] = (double) rate / bestLag;
        ++index;
    }
    char buf[200];
    std::snprintf (buf, sizeof buf, "centroid %.0f / %.0f / %.0f Hz, f0 %.1f / %.1f / %.1f Hz, purity %.0f / %.0f / %.0f dB",
                   centroid[0], centroid[1], centroid[2], f0[0], f0[1], f0[2], purity[0], purity[1], purity[2]);
    const bool ordered = centroid[0] < 0.92 * centroid[1] && centroid[2] > 1.08 * centroid[1];
    bool pitched = std::min ({ purity[0], purity[1], purity[2] }) > 20.0;
    for (double f : f0) pitched = pitched && std::abs (f - 110.0) < 1.5;
    check (ordered && pitched, "Formant Shift moves resonances, keeps carrier pitch", buf);
}

void widthAndResonanceDiffer()
{
    const int rate = 48000;
    const auto m = makeMaterial (rate, 0.8);
    const int a = (int) (0.05 * rate), b = (int) (0.53 * rate);
    const auto spectrumFor = [&] (float width, float resonance)
    {
        Params q = neutral (true);
        q.nuVoWidth = width; q.nuVoResonance = resonance;
        return spectrumDb (render (rate, m, Mode::nuVo, q), rate, a, b, 6000.0, 110.0);
    };
    // Contrast of the harmonic envelope: spread (dB) of harmonic levels.
    const auto spread = [] (const std::vector<double>& s)
    {
        double mean = 0.0; for (double v : s) mean += v; mean /= (double) s.size();
        double var = 0.0; for (double v : s) var += (v - mean) * (v - mean);
        return std::sqrt (var / (double) s.size());
    };
    const auto base = spectrumFor (0.5f, 0.5f);
    const auto wide = spectrumFor (1.0f, 0.5f), narrow = spectrumFor (0.0f, 0.5f);
    const auto soft = spectrumFor (0.5f, 0.0f), sharp = spectrumFor (0.5f, 1.0f);
    double distance = 0.0;
    for (size_t i = 0; i < wide.size(); ++i)
        distance += std::abs ((wide[i] - base[i]) - (soft[i] - base[i]));
    distance /= (double) wide.size();
    char buf[200];
    std::snprintf (buf, sizeof buf, "contrast dB: width 0/50/100%% %.1f/%.1f/%.1f, resonance 0/100%% %.1f/%.1f; wide vs soft %.1f dB",
                   spread (narrow), spread (base), spread (wide), spread (soft), spread (sharp), distance);
    const bool ok = spread (sharp) > spread (base) + 1.0 && spread (soft) < spread (base) - 1.0 && distance > 1.0;
    check (ok, "Formant Width and Resonance act differently", buf);
}

void jumpsAreSmoothed()
{
    const int rate = 48000;
    const auto m = makeMaterial (rate, 0.8);
    Params from = neutral(), to = neutral();
    from.nuVoShiftSemis = -6.0f; from.nuVoPresenceDb = -12.0f; from.nuVoWidth = 0.0f;
    to.nuVoShiftSemis = 6.0f;    to.nuVoPresenceDb = 12.0f;    to.nuVoWidth = 1.0f; to.nuVoResonance = 1.0f;
    const int at = ((int) (0.3 * rate) / 256) * 256;
    const auto out = render (rate, m, Mode::nuVo, from, at, &to);
    const auto a = render (rate, m, Mode::nuVo, from), b = render (rate, m, Mode::nuVo, to);
    const auto maxStep = [] (const Samples& x, int s, int e)
    {
        double v = 0.0;
        for (int i = s + 1; i < e; ++i) v = std::max (v, (double) std::abs (x[(size_t) i] - x[(size_t) i - 1]));
        return v;
    };
    const int w = (int) (0.06 * rate);
    const double around = maxStep (out, at - 64, at + w);
    const double steady = std::max (maxStep (a, at - 64, at + w), maxStep (b, at - 64, at + w));
    char buf[96];
    std::snprintf (buf, sizeof buf, "max step %.4f vs steady %.4f", around, steady);
    check (around <= 1.25 * steady, "parameter jumps produce no output step", buf);
}

void fricativeOnlyAttenuates()
{
    const int rate = 48000;
    const auto m = makeMaterial (rate, 0.8);
    const int fa = (int) (0.45 * rate), fb = (int) (0.51 * rate);  // inside the noise burst
    Params on = neutral(); on.unvoiced = true;
    Params trimmed = on; trimmed.nuVoFricativeDb = -48.0f;
    const auto base = render (rate, m, Mode::nuVo, on), cut = render (rate, m, Mode::nuVo, trimmed);
    const double drop = rmsDb (base, fa, fb) - rmsDb (cut, fa, fb);
    // During vowels the passthrough gate is nearly shut, so the trim may only
    // make a negligible difference there.
    Samples diff (base.size());
    for (size_t i = 0; i < base.size(); ++i) diff[i] = base[i] - cut[i];
    const double vowelDiff = rmsDb (diff, (int) (0.05 * rate), (int) (0.40 * rate))
                           - rmsDb (base, (int) (0.05 * rate), (int) (0.40 * rate));
    Params off = neutral(), offTrim = off; offTrim.nuVoFricativeDb = -48.0f;
    const bool inertWhenOff = render (rate, m, Mode::nuVo, off) == render (rate, m, Mode::nuVo, offTrim);
    Params boost = on; boost.nuVoFricativeDb = 12.0f;   // out of range: clamped to 0 dB
    const bool noBoost = render (rate, m, Mode::nuVo, boost) == base;
    char buf[160];
    std::snprintf (buf, sizeof buf, "burst drop %.1f dB at -48 dB, vowels %.1f dB, inert when off %d, no boost %d",
                   drop, vowelDiff, (int) inertWhenOff, (int) noBoost);
    check (drop > 30.0 && vowelDiff < -40.0 && inertWhenOff && noBoost,
           "Fricative trims only the Unvoiced passthrough", buf);
}
} // namespace

int main()
{
    std::printf ("LPC Voice Lab - Alpha 0.5.4 NuVo tuning test\n\n");
    talkBoxIgnoresTuning();
    everyControlActs();
    extremesStayStable();
    shiftMovesFormantsNotPitch();
    widthAndResonanceDiffer();
    jumpsAreSmoothed();
    fricativeOnlyAttenuates();
    std::printf ("\n%s\n", failures == 0 ? "all checks passed" : "FAILURES PRESENT");
    return failures == 0 ? 0 : 1;
}
