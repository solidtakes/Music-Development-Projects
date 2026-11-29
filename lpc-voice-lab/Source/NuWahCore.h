#pragma once

#include "TalkBoxCore.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace lpc
{
// Alpha 0.6.0 NuWah (experimental). The instrument itself drives a talking
// vowel filter: no microphone. An envelope follower (or the manual Mouth
// Position) moves the mouth through OOH - AH - EEE. Each mouth shape is the
// all-pole vowel model the LPC engines fit (five resonances), realised as a
// cascade of resonators (Klatt-style) built from trapezoidal state-variable
// filters, which stay stable and click-free while their frequencies move.
// A two-multiplier lattice was tried first and produced transients when its
// high-Q coefficients were modulated. The output is normalised by the
// cascade's own gain for the current vowel, so the level stays put across
// vowels without any signal-driven gain riding.
// Inspired by the DigiTech Talker NuWah program; the original algorithm is
// not known and nothing here claims to match it.
struct NuWahParams
{
    float sensitivityDb = 0.0f;  // -24..+24, detector gain
    float attackMs = 10.0f;      // 1..200
    float releaseMs = 150.0f;    // 10..1000
    float sweep = 1.0f;          // 0..1, how far the envelope moves the mouth
    float resonance = 0.5f;      // 0..1, formant bandwidth x2 .. x0.5
    float sizeSemis = 0.0f;      // -6..+6, formant frequencies
    float mouth = 0.0f;          // 0..1, OOH .. AH .. EEE (manual, or resting point)
    float smoothingMs = 20.0f;   // 0..200, mouth movement smoothing
    float wet = 1.0f, dry = 0.0f;
    bool manual = false, reverse = false, natural = false;
};

class NuWahCore
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? (float) sampleRate : 44100.0f;
        delay.prepare (sr);   // the engines' 25 ms lookahead: identical latency
        attackCoef = releaseCoef = 1.0f;
        mixCoef = 1.0f - std::exp (-1.0f / (0.020f * sr));
        for (int k = 0; k < kRef; ++k)
        {
            const double hz = std::min (60.0 * std::pow (150.0, k / (double) (kRef - 1)), 0.45 * sr);
            refTan[k] = std::tan (3.14159265358979 * hz / sr);
            refCos[k] = std::cos (6.28318530717959 * hz / sr);
            refWeight[k] = 1.0 / hz;
        }
        levelCoef = 1.0f - std::exp (-1.0f / (0.005f * sr));
        reset();
    }

    void reset() noexcept
    {
        delay.resetAll();
        for (auto& v : s1) v = 0.0f;
        for (auto& v : s2) v = 0.0f;
        levelStep = 0.0f;
        envelope = 0.0f;
        meanSquare = 0.0f;
        previous = 0.0f;
        position = targetPosition();
        controlCounter = 0;
        computeFilter (position, g, r);
        for (int j = 0; j < kFormants; ++j) gStep[j] = rStep[j] = 0.0f;
        level = normalisation (g, r);
        emphasis = emphasisTarget();
        wet = params.wet; dry = params.dry;
    }

    void setParams (const NuWahParams& p) noexcept
    {
        const auto finite = [] (float v, float lo, float hi, float d)
        { return std::isfinite (v) ? std::clamp (v, lo, hi) : d; };
        params.sensitivityDb = finite (p.sensitivityDb, -24.0f, 24.0f, 0.0f);
        params.attackMs = finite (p.attackMs, 1.0f, 200.0f, 10.0f);
        params.releaseMs = finite (p.releaseMs, 10.0f, 1000.0f, 150.0f);
        params.sweep = finite (p.sweep, 0.0f, 1.0f, 1.0f);
        params.resonance = finite (p.resonance, 0.0f, 1.0f, 0.5f);
        params.sizeSemis = finite (p.sizeSemis, -6.0f, 6.0f, 0.0f);
        params.mouth = finite (p.mouth, 0.0f, 1.0f, 0.0f);
        params.smoothingMs = finite (p.smoothingMs, 0.0f, 200.0f, 20.0f);
        params.wet = finite (p.wet, 0.0f, 1.0f, 1.0f);
        params.dry = finite (p.dry, 0.0f, 1.0f, 0.0f);
        params.manual = p.manual; params.reverse = p.reverse; params.natural = p.natural;
        attackCoef = 1.0f - std::exp (-1.0f / (0.001f * params.attackMs * sr));
        releaseCoef = 1.0f - std::exp (-1.0f / (0.001f * params.releaseMs * sr));
        sensitivity = std::pow (10.0f, params.sensitivityDb / 20.0f);
        smoothCoef = params.smoothingMs <= 0.0f ? 1.0f
                   : 1.0f - std::exp (-(float) kControl / (0.001f * params.smoothingMs * sr));
    }

    int latencySamples() const noexcept { return delay.lookaheadSamples(); }
    int readySamples() const noexcept { return latencySamples() + (int) (0.010f * sr); }
    float mouthPosition() const noexcept { return position; }

    void process (const float* in, float* outL, float* outR, int count) noexcept
    {
        for (int i = 0; i < count; ++i)
        {
            float live = in[i];
            live = std::isfinite (live) ? std::clamp (live, -16.0f, 16.0f) : 0.0f;

            // Detector on the live input: it leads the delayed audio it shapes.
            // 5 ms mean-square level first, so Attack and Release act on the
            // instrument's level rather than on its waveform ripple.
            meanSquare += levelCoef * (live * live - meanSquare);
            const float rect = std::sqrt (meanSquare) * 1.41421356f * sensitivity;
            envelope += (rect > envelope ? attackCoef : releaseCoef) * (rect - envelope);
            if (envelope < 1.0e-12f) envelope = 0.0f;

            float delayed, unused;
            delay.delay (live, 0.0f, delayed, unused);

            if (controlCounter-- <= 0)
            {
                controlCounter = kControl - 1;
                position += smoothCoef * (targetPosition() - position);
                float ng[kFormants], nr[kFormants];
                computeFilter (position, ng, nr);
                for (int j = 0; j < kFormants; ++j)
                {
                    gStep[j] = (ng[j] - g[j]) / (float) kControl;
                    rStep[j] = (nr[j] - r[j]) / (float) kControl;
                }
                levelStep = (normalisation (ng, nr) - level) / (float) kControl;
            }
            for (int j = 0; j < kFormants; ++j) { g[j] += gStep[j]; r[j] += rStep[j]; }
            level += levelStep;
            emphasis += mixCoef * (emphasisTarget() - emphasis);
            wet += mixCoef * (params.wet - wet);
            dry += mixCoef * (params.dry - dry);

            // Classic: TalkBox-style first-difference brightness before the vowel filter.
            float x = delayed - emphasis * previous;
            previous = delayed;
            for (int j = 0; j < kFormants; ++j)   // resonator cascade, unity gain at DC
            {
                const float gj = g[j], twoR = 2.0f * r[j];
                const float hp = (x - (twoR + gj) * s1[j] - s2[j]) / (1.0f + gj * (twoR + gj));
                const float bp = gj * hp + s1[j];
                s1[j] = gj * hp + bp;
                const float lp = gj * bp + s2[j];
                s2[j] = gj * bp + lp;
                x = lp;
            }
            float y = x * level;
            if (! std::isfinite (y))
            {
                for (int j = 0; j < kFormants; ++j) s1[j] = s2[j] = 0.0f;
                y = 0.0f;
            }
            if (std::abs (y) > 3.0f) y = std::copysign (3.0f + std::tanh (std::abs (y) - 3.0f), y);
            const float out = wet * y + dry * delayed;
            outL[i] = out;
            outR[i] = out;
        }
        for (int j = 0; j < kFormants; ++j)
        {
            if (std::abs (s1[j]) < 1.0e-20f) s1[j] = 0.0f;
            if (std::abs (s2[j]) < 1.0e-20f) s2[j] = 0.0f;
        }
    }

private:
    static constexpr int kFormants = 5, kControl = 16;

    float targetPosition() const noexcept
    {
        if (params.manual) return params.mouth;
        const float db = 20.0f * std::log10 (envelope + 1.0e-9f);
        const float drive = std::clamp ((db + 36.0f) / 24.0f, 0.0f, 1.0f);  // -36..-12 dBFS (detector level)
        return std::clamp (params.mouth + (params.reverse ? -1.0f : 1.0f) * params.sweep * drive, 0.0f, 1.0f);
    }

    float emphasisTarget() const noexcept { return params.natural ? 0.0f : 0.6f; }

    // Output level: the inverse RMS gain of the emphasis + resonator cascade over
    // 24 log-spaced frequencies (60 Hz - 9 kHz), weighted 1/f like most
    // instruments. It depends only on the current vowel and settings, so it
    // follows the mouth exactly and never pumps with the playing.
    float normalisation (const float* gg, const float* rr) const noexcept
    {
        double sum = 0.0, weights = 0.0;
        for (int k = 0; k < kRef; ++k)
        {
            double power = 1.0;
            for (int j = 0; j < kFormants; ++j)
            {
                const double w = refTan[k] / gg[j], a = 1.0 - w * w, b = 2.0 * rr[j] * w;
                power /= a * a + b * b;
            }
            const double e = emphasisTarget();
            power *= 1.0 + e * e - 2.0 * e * refCos[k];
            sum += power * refWeight[k];
            weights += refWeight[k];
        }
        return (float) std::clamp (1.0 / std::sqrt (sum / weights + 1.0e-12), 0.01, 100.0);
    }

    // Mouth position -> five formants -> resonator coefficients.
    void computeFilter (float m, float* gOut, float* rOut) const noexcept
    {
        struct Vowel { float f[4], b[4]; };
        static constexpr Vowel ooh { { 300.0f, 870.0f, 2240.0f, 3300.0f }, { 60.0f, 90.0f, 130.0f, 200.0f } };
        static constexpr Vowel ah  { { 730.0f, 1090.0f, 2440.0f, 3400.0f }, { 90.0f, 110.0f, 160.0f, 220.0f } };
        static constexpr Vowel eee { { 270.0f, 2290.0f, 3010.0f, 3700.0f }, { 60.0f, 100.0f, 150.0f, 220.0f } };
        const Vowel& a = m < 0.5f ? ooh : ah;
        const Vowel& b = m < 0.5f ? ah : eee;
        float t = m < 0.5f ? 2.0f * m : 2.0f * m - 1.0f;
        t = t * t * (3.0f - 2.0f * t);  // smooth glide through each vowel

        const float size = std::exp2 (params.sizeSemis / 12.0f);
        const float widen = std::exp2 ((0.5f - params.resonance) * 2.0f) * (params.natural ? 1.4f : 0.75f);
        float freq[kFormants], band[kFormants];
        for (int i = 0; i < 4; ++i)
        {
            freq[i] = std::exp ((1.0f - t) * std::log (a.f[i]) + t * std::log (b.f[i])) * size;
            band[i] = ((1.0f - t) * a.b[i] + t * b.b[i]) * widen;
        }
        // Classic keeps TalkBox's nasal honk; Natural places a soft, broad air band.
        freq[4] = params.natural ? 4500.0f : 1000.0f * size;
        band[4] = params.natural ? 1800.0f : 220.0f * widen;
        for (int i = 0; i < kFormants; ++i)
        {
            const float f = std::clamp (freq[i], 40.0f, 0.45f * sr);
            gOut[i] = std::tan (3.14159265f * f / sr);
            rOut[i] = 0.5f * std::max (band[i], 20.0f) / f;   // 1 / (2Q), Q = f / bandwidth
        }
    }

    float sr = 44100.0f;
    NuWahParams params;
    mdatb::Unvoiced delay;
    float g[kFormants] {}, r[kFormants] {}, gStep[kFormants] {}, rStep[kFormants] {};
    float s1[kFormants] {}, s2[kFormants] {};
    static constexpr int kRef = 24;
    double refTan[kRef] {}, refCos[kRef] {}, refWeight[kRef] {};
    float level = 1.0f, levelStep = 0.0f;
    float meanSquare = 0.0f, levelCoef = 1.0f;
    float envelope = 0.0f, sensitivity = 1.0f, attackCoef = 1.0f, releaseCoef = 1.0f;
    float position = 0.0f, smoothCoef = 1.0f;
    float emphasis = 0.6f, previous = 0.0f, wet = 1.0f, dry = 0.0f, mixCoef = 1.0f;
    int controlCounter = 0;
};
}
