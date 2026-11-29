/*
 * LPC Voice Lab - Alpha 0.6.0 NuWah (experimental) offline checks, JUCE-free.
 *
 * Synthetic synth bass, clavinet, guitar and drums drive the engine with no
 * microphone. Checks latency, output level, envelope tracking (forward and
 * reverse), vowel ordering, formant smoothing independent of attack/release,
 * Classic vs Natural, extreme-setting stability, manual-mouth automation, and
 * switching between TalkBox / NuVo / NuWah through EngineSwitch, including
 * that TalkBox and NuVo pass through EngineSwitch untouched.
 */

#include "EngineSwitch.h"

#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace
{
constexpr double pi = 3.141592653589793;
using Samples = std::vector<float>;
using lpc::NuWahCore;
using lpc::NuWahParams;
using lpc::VoiceMode;
int failures = 0;

void check (bool ok, const std::string& what, const std::string& detail = {})
{
    std::printf ("%-56s %s   %s\n", what.c_str(), ok ? "ok" : "FAIL", detail.c_str());
    if (! ok) ++failures;
}

double rmsDb (const Samples& x, int a, int b)
{
    double s = 0;
    for (int i = a; i < b; ++i) s += (double) x[(size_t) i] * x[(size_t) i];
    return 10.0 * std::log10 (s / std::max (1, b - a) + 1e-30);
}

// Four instruments, 2 s each; notes every 250 ms with natural decays.
Samples instrument (int kind, int rate, double seconds = 2.0)
{
    const int n = (int) (rate * seconds);
    Samples x ((size_t) n);
    std::mt19937 rng (3 + kind);
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    const double notes[] { 55.0, 65.4, 73.4, 82.4, 98.0, 110.0, 82.4, 61.7 };
    std::vector<float> ks;   // Karplus-Strong string
    size_t ksPos = 0;
    double phase = 0;
    for (int i = 0; i < n; ++i)
    {
        const double t = (double) i / rate;
        const int note = (int) (t / 0.25);
        const double since = t - note * 0.25;
        const double f = notes[note % 8] * (kind == 1 ? 4.0 : kind == 2 ? 2.0 : 1.0);
        double v = 0;
        if (kind == 0)        // synth bass: saw, quick attack, moderate decay
        {
            phase += f / rate; if (phase >= 1) phase -= 1;
            v = 0.5 * (2 * phase - 1) * std::min (1.0, since / 0.005) * std::exp (-since * 4.0);
        }
        else if (kind == 1)   // clavinet: narrow pulse, sharp pluck
        {
            phase += f / rate; if (phase >= 1) phase -= 1;
            v = 0.45 * (phase < 0.12 ? 1.0 : -0.136) * std::exp (-since * 9.0);
        }
        else if (kind == 2)   // guitar: plucked string
        {
            if (since * rate < 1.0)
            {
                ks.assign ((size_t) std::max (2, (int) (rate / f)), 0.0f);
                for (auto& s : ks) s = 0.5f * u (rng);
                ksPos = 0;
            }
            if (! ks.empty())
            {
                const size_t next = (ksPos + 1) % ks.size();
                const float out = ks[ksPos];
                ks[ksPos] = 0.996f * 0.5f * (ks[ksPos] + ks[next]);
                ksPos = next;
                v = out;
            }
        }
        else                  // drums: kick on beats, noise snare off-beats, hats
        {
            const bool snare = note % 2 == 1;
            if (! snare) v = 0.8 * std::sin (2 * pi * (50.0 * since + 60.0 * (1 - std::exp (-since * 30)) / 30)) * std::exp (-since * 12);
            else v = 0.4 * u (rng) * std::exp (-since * 18);
            const double hat = std::fmod (t, 0.125);
            v += 0.1 * u (rng) * std::exp (-hat * 60);
        }
        x[(size_t) i] = (float) v;
    }
    return x;
}
const char* names[] { "synth bass", "clavinet", "guitar", "drums" };

Samples run (int rate, const Samples& in, const NuWahParams& p, std::vector<float>* pos = nullptr,
             int changeAt = -1, const NuWahParams* changed = nullptr)
{
    NuWahCore core;
    core.prepare (rate);
    core.setParams (p);
    core.reset();
    Samples l (in.size()), r (in.size());
    const int block = 128;
    for (size_t off = 0; off < in.size(); off += block)
    {
        if (changed != nullptr && (int) off >= changeAt) core.setParams (*changed);
        const int count = (int) std::min ((size_t) block, in.size() - off);
        core.process (in.data() + off, l.data() + off, r.data() + off, count);
        if (pos != nullptr) pos->push_back (core.mouthPosition());
    }
    return l;
}

void latencyMatchesLpcEngines()
{
    bool ok = true;
    std::string detail;
    for (int rate : { 44100, 48000, 96000 })
    {
        Samples impulse ((size_t) rate / 4, 0.0f);
        impulse[100] = 1.0f;
        NuWahParams p; p.wet = 0.0f; p.dry = 1.0f;
        const auto out = run (rate, impulse, p);
        int at = -1;
        for (size_t i = 0; i < out.size(); ++i) if (std::abs (out[i]) > 0.5f) { at = (int) i - 100; break; }
        lpc::VoiceEngine lpcEngine; lpcEngine.prepare (rate);
        ok = ok && at == lpcEngine.latencySamples();
        detail += std::to_string (rate) + ":" + std::to_string (at) + " ";
    }
    check (ok, "NuWah latency equals the LPC engines' fixed lookahead", detail);
}

void levelsPerInstrument()
{
    const int rate = 48000;
    std::string detail;
    bool ok = true;
    for (bool natural : { false, true })
        for (int kind = 0; kind < 4; ++kind)
        {
            const auto in = instrument (kind, rate);
            NuWahParams p; p.natural = natural;
            const auto out = run (rate, in, p);
            const double change = rmsDb (out, rate / 10, (int) in.size()) - rmsDb (in, rate / 10, (int) in.size());
            // Crest factor (peak over RMS) may not grow much: no level pumping spikes.
            const auto crest = [&] (const Samples& x)
            {
                double pk = 0; for (int i = rate / 10; i < (int) x.size(); ++i) pk = std::max (pk, (double) std::abs (x[(size_t) i]));
                return 20 * std::log10 (pk + 1e-30) - rmsDb (x, rate / 10, (int) x.size());
            };
            const double crestChange = crest (out) - crest (in);
            ok = ok && std::abs (change) <= 9.0 && crestChange <= 6.0;
            char buf[64];
            std::snprintf (buf, sizeof buf, "%s%s %s %+.1f (crest %+.1f)", detail.empty() ? "" : ", ", natural ? "N" : "C", names[kind], change, crestChange);
            detail += buf;
        }
    check (ok, "level within 9 dB of input, crest +6 dB at most", detail + " dB");
}

void envelopeDrivesMouth()
{
    const int rate = 48000;
    const auto in = instrument (1, rate);   // clavinet plucks every 250 ms
    std::vector<float> fwd, rev;
    // A short "quack" setting: the default 150 ms release is slower than this
    // clavinet's decay, so the mouth would not close between plucks.
    NuWahParams f; f.attackMs = 5.0f; f.releaseMs = 60.0f;
    NuWahParams r = f; r.reverse = true; r.mouth = 1.0f;
    run (rate, in, f, &fwd);
    run (rate, in, r, &rev);
    // Blocks of 128: attack phase ~ 10-40 ms after each note, tail ~ 200-245 ms.
    double fAttack = 0, fTail = 0, rAttack = 0, rTail = 0;
    int nA = 0, nT = 0;
    for (size_t b = 0; b < fwd.size(); ++b)
    {
        const double t = std::fmod (b * 128.0 / rate, 0.25);
        if (t > 0.035 && t < 0.065) { fAttack += fwd[b]; rAttack += rev[b]; ++nA; }
        if (t > 0.20 && t < 0.245) { fTail += fwd[b]; rTail += rev[b]; ++nT; }
    }
    fAttack /= nA; fTail /= nT; rAttack /= nA; rTail /= nT;
    char buf[160];
    std::snprintf (buf, sizeof buf, "mouth forward attack %.2f / tail %.2f, reverse attack %.2f / tail %.2f",
                   fAttack, fTail, rAttack, rTail);
    check (fAttack > fTail + 0.25 && rAttack < rTail - 0.25, "envelope opens the mouth on attacks, reverse inverts", buf);
}

// Band energy (dB) of out in [lo, hi] Hz by a sparse DFT over [a, b).
double bandDb (const Samples& x, int rate, int a, int b, double lo, double hi)
{
    double power = 0;
    for (double hz = lo; hz <= hi; hz += 50.0)
    {
        double re = 0, im = 0;
        for (int i = a; i < b; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (2 * pi * (i - a) / (b - a));
            re += w * x[(size_t) i] * std::cos (2 * pi * hz * i / rate);
            im -= w * x[(size_t) i] * std::sin (2 * pi * hz * i / rate);
        }
        power += re * re + im * im;
    }
    return 10 * std::log10 (power + 1e-30);
}

void vowelsAreOrdered()
{
    const int rate = 48000;
    Samples saw ((size_t) rate / 2);
    double ph = 0;
    for (auto& s : saw) { ph += 110.0 / rate; if (ph >= 1) ph -= 1; s = (float) (0.4 * (2 * ph - 1)); }
    double f2[3], f1[3];
    int idx = 0;
    for (float m : { 0.0f, 0.5f, 1.0f })
    {
        NuWahParams p; p.manual = true; p.mouth = m; p.natural = true;
        const auto out = run (rate, saw, p);
        f1[idx] = bandDb (out, rate, rate / 4, rate / 4 + 4096, 600, 800) - bandDb (out, rate, rate / 4, rate / 4 + 4096, 250, 350);
        f2[idx++] = bandDb (out, rate, rate / 4, rate / 4 + 4096, 2000, 2500) - bandDb (out, rate, rate / 4, rate / 4 + 4096, 700, 1000);
    }
    char buf[160];
    std::snprintf (buf, sizeof buf, "F1 band (650-800 vs 300 Hz) OOH/AH/EEE %+.1f/%+.1f/%+.1f dB; F2 band (2-2.5k vs 0.7-1k) %+.1f/%+.1f/%+.1f dB",
                   f1[0], f1[1], f1[2], f2[0], f2[1], f2[2]);
    check (f1[1] > f1[0] + 6 && f1[1] > f1[2] + 6 && f2[2] > f2[0] + 10 && f2[2] > f2[1] + 6,
           "OOH / AH / EEE place their formants as expected", buf);
}

void smoothingIndependentOfAttackRelease()
{
    const int rate = 48000;
    Samples quiet ((size_t) rate, 0.0f);
    const auto stepTime = [&] (float smoothingMs, float attackMs, float releaseMs)
    {
        NuWahParams a; a.manual = true; a.mouth = 0.0f; a.smoothingMs = smoothingMs; a.attackMs = attackMs; a.releaseMs = releaseMs;
        NuWahParams b = a; b.mouth = 1.0f;
        std::vector<float> pos;
        run (rate, quiet, a, &pos, rate / 4, &b);
        const size_t start = (size_t) (rate / 4) / 128;
        for (size_t i = start; i < pos.size(); ++i) if (pos[i] >= 0.9f) return (i - start) * 128.0 * 1000.0 / rate;
        return 1e9;
    };
    const double fast = stepTime (0.0f, 10.0f, 150.0f), slow = stepTime (200.0f, 10.0f, 150.0f);
    const double slowOtherEnv = stepTime (200.0f, 1.0f, 1000.0f);
    char buf[160];
    std::snprintf (buf, sizeof buf, "manual step to 90%%: smoothing 0 ms %.0f ms, 200 ms %.0f ms (attack/release changed: %.0f ms)",
                   fast, slow, slowOtherEnv);
    check (fast <= 6.0 && slow > 300.0 && slow < 700.0 && slow == slowOtherEnv,
           "Formant Smoothing works independently of Attack / Release", buf);
}

void profilesDiffer()
{
    const int rate = 48000;
    const auto in = instrument (0, rate);
    NuWahParams c, n; n.natural = true;
    const auto a = run (rate, in, c), b = run (rate, in, n);
    const int s = rate / 2;
    const double nasal = (bandDb (a, rate, s, s + 4096, 900, 1100) - bandDb (a, rate, s, s + 4096, 200, 400))
                       - (bandDb (b, rate, s, s + 4096, 900, 1100) - bandDb (b, rate, s, s + 4096, 200, 400));
    char buf[96];
    std::snprintf (buf, sizeof buf, "Classic has %+.1f dB more 1 kHz nasal band relative to lows", nasal);
    check (nasal > 3.0, "Classic and Natural profiles differ as designed", buf);
}

void extremesStable()
{
    std::mt19937 rng (21);
    std::uniform_real_distribution<float> u (0.0f, 1.0f);
    int cases = 0, bad = 0;
    double worstPeak = 0, worstTail = -400;
    for (int rate : { 44100, 48000, 96000 })
        for (int kind = 0; kind < 6; ++kind)
        {
            Samples in = kind < 4 ? instrument (kind, rate, 1.0) : Samples ((size_t) rate, 0.0f);
            if (kind == 4) for (auto& s : in) s = 0.9f * (u (rng) * 2 - 1);       // loud noise
            if (kind == 5) for (size_t i = 0; i < in.size() / 2; ++i) in[i] = 0.7f; // DC step
            in.resize (in.size() + (size_t) rate / 4, 0.0f);                      // silence tail
            for (int k = 0; k < 6; ++k)
            {
                NuWahParams p;
                p.resonance = k < 2 ? 1.0f : u (rng); p.sizeSemis = k == 0 ? 6.0f : k == 1 ? -6.0f : 12 * u (rng) - 6;
                p.sensitivityDb = k == 0 ? 24.0f : 48 * u (rng) - 24; p.attackMs = k == 0 ? 1.0f : 1 + 199 * u (rng);
                p.releaseMs = k == 0 ? 10.0f : 10 + 990 * u (rng); p.smoothingMs = k < 2 ? 0.0f : 200 * u (rng);
                p.sweep = u (rng); p.mouth = u (rng); p.natural = k % 2 == 1; p.reverse = k == 3; p.manual = k == 4;
                p.wet = 1.0f; p.dry = k == 5 ? 1.0f : 0.0f;
                ++cases;
                const auto out = run (rate, in, p);
                bool finite = true;
                double peak = 0;
                for (float x : out) { finite = finite && std::isfinite (x); peak = std::max (peak, (double) std::abs (x)); }
                const int n = (int) out.size();
                const double tail = rmsDb (out, n - rate / 20, n);
                worstPeak = std::max (worstPeak, peak);
                worstTail = std::max (worstTail, tail);
                if (! finite || peak > 4.0 + p.dry || tail > -80.0) ++bad;
            }
        }
    char buf[160];
    std::snprintf (buf, sizeof buf, "%d cases (4 instruments, noise, DC; 3 rates), peak %.2f (cap 4 + dry), silence tail %.1f dBFS",
                   cases, worstPeak, worstTail);
    check (bad == 0, "extreme NuWah settings stay finite and stable", buf);
}

void manualAutomationIsSmooth()
{
    const int rate = 48000;
    Samples saw ((size_t) rate * 2);
    double ph = 0;
    for (auto& s : saw) { ph += 98.0 / rate; if (ph >= 1) ph -= 1; s = (float) (0.4 * (2 * ph - 1)); }
    NuWahCore core;
    core.prepare (rate);
    NuWahParams p; p.manual = true; p.smoothingMs = 0.0f;
    core.setParams (p);
    core.reset();
    Samples out (saw.size()), right (saw.size());
    const int block = 64;
    double worstJump = 0, steadyJump = 0;
    for (size_t off = 0; off < saw.size(); off += block)
    {
        // Host automation: mouth swept 0 -> 1 -> 0 over 2 s, per 64-sample block.
        const double t = (double) off / rate;
        p.mouth = (float) (t < 1.0 ? t : 2.0 - t);
        core.setParams (p);
        core.process (saw.data() + off, out.data() + off, right.data() + off, block);
    }
    // Sample-to-sample jumps beyond what the saw's own reset produces.
    for (size_t i = (size_t) rate / 10 + 1; i < out.size(); ++i)
    {
        const double d = std::abs (out[i] - out[i - 1]);
        worstJump = std::max (worstJump, d);
    }
    NuWahParams fixed = p; fixed.mouth = 0.5f;
    const auto still = run (rate, saw, fixed);
    for (size_t i = (size_t) rate / 10 + 1; i < still.size(); ++i)
        steadyJump = std::max (steadyJump, (double) std::abs (still[i] - still[i - 1]));
    bool finite = true;
    for (float x : out) finite = finite && std::isfinite (x);
    char buf[96];
    std::snprintf (buf, sizeof buf, "max step %.3f while automating vs %.3f held", worstJump, steadyJump);
    check (finite && worstJump < 2.0 * steadyJump, "manual Mouth Position automation stays click-free", buf);
}

void engineSwitching()
{
    const int rate = 48000;
    const int n = rate * 3;
    Samples voice ((size_t) n), carrier ((size_t) n);
    double ph = 0, vp = 0;
    for (int i = 0; i < n; ++i)
    {
        ph += 110.0 / rate; if (ph >= 1) ph -= 1;
        vp += 140.0 / rate; if (vp >= 1) vp -= 1;
        carrier[(size_t) i] = (float) (0.4 * (2 * ph - 1));
        voice[(size_t) i] = (float) (0.3 * std::sin (2 * pi * vp) + 0.1 * std::sin (6 * pi * vp));
    }
    mdatb::TalkBoxCore::Params p; p.dry = 0.0f;
    NuWahParams w;
    const auto render = [&] (std::vector<std::pair<int, VoiceMode>> switches, VoiceMode initial)
    {
        lpc::EngineSwitch e;
        e.setMode (initial);
        e.prepare (rate);
        Samples l ((size_t) n), r ((size_t) n);
        size_t s = 0;
        VoiceMode m = initial;
        for (int off = 0; off < n; off += 256)
        {
            while (s < switches.size() && switches[s].first <= off) m = switches[s++].second;
            e.setMode (m);
            e.setParams (p, w);
            e.process (voice.data() + off, carrier.data() + off, l.data() + off, r.data() + off, std::min (256, n - off));
        }
        return l;
    };
    // TalkBox and NuVo through EngineSwitch equal VoiceEngine alone.
    bool same = true;
    for (VoiceMode m : { VoiceMode::talkBox, VoiceMode::nuVo })
    {
        lpc::VoiceEngine v;
        v.setMode (m);
        v.prepare (rate);
        Samples l ((size_t) n), r ((size_t) n);
        for (int off = 0; off < n; off += 256)
        {
            v.setMode (m);
            v.setParams (p);
            v.process (voice.data() + off, carrier.data() + off, l.data() + off, r.data() + off, std::min (256, n - off));
        }
        same = same && render ({}, m) == l;
    }
    check (same, "TalkBox / NuVo through EngineSwitch are bit-identical");

    const int a = 256 * 120, b = 256 * 240, c = 256 * 400;
    const auto out = render ({ { a, VoiceMode::nuWah }, { b, VoiceMode::nuVo }, { c, VoiceMode::talkBox } }, VoiceMode::talkBox);
    bool finite = true;
    int longestQuiet = 0, run = 0;
    const int win = rate / 200;
    for (int i = rate / 10; i + win < n; i += win)
    {
        finite = finite && std::isfinite (out[(size_t) i]);
        const bool quiet = rmsDb (out, i, i + win) < -60.0;
        run = quiet ? run + 1 : 0;
        longestQuiet = std::max (longestQuiet, run);
    }
    // After each switch settles, the output equals that engine started fresh at the switch.
    const auto nuWahFresh = render ({ { a, VoiceMode::nuWah } }, VoiceMode::talkBox);
    double settledDiff = 0;
    for (int i = a + rate / 5; i < b; ++i) settledDiff = std::max (settledDiff, (double) std::abs (out[(size_t) i] - nuWahFresh[(size_t) i]));
    char buf[120];
    std::snprintf (buf, sizeof buf, "TB->NuWah->NuVo->TB: longest quiet %d ms, settled NuWah diff %.2g", longestQuiet * 5, settledDiff);
    check (finite && longestQuiet == 0 && settledDiff == 0.0, "switching to and from NuWah has no dropout", buf);
}
} // namespace

int main()
{
    std::printf ("LPC Voice Lab - Alpha 0.6.0 NuWah (experimental) test\n\n");
    latencyMatchesLpcEngines();
    levelsPerInstrument();
    envelopeDrivesMouth();
    vowelsAreOrdered();
    smoothingIndependentOfAttackRelease();
    profilesDiffer();
    extremesStable();
    manualAutomationIsSmooth();
    engineSwitching();
    std::printf ("\n%s\n", failures == 0 ? "all checks passed" : "FAILURES PRESENT");
    return failures == 0 ? 0 : 1;
}
