/*
 * LPC VOCODER Alpha 0.6.1 Articulation Lab - per-sample articulation stage.
 *
 * Framework-free, like TalkBoxCore. One instance per engine. It works on the
 * full-rate signals around the LPC core and never touches the LPC frames, so
 * it adds no latency: detectors that need to lead the audio read the live
 * modulator, which runs ahead of the delayed path by the existing 25 ms
 * lookahead.
 *
 *  - Rolled R (Trill Depth, Trill Sensitivity): a fast level envelope of the
 *    voice is band-passed around 15-40 Hz in the dB domain. When that
 *    modulation is deep relative to the slower syllable band, the actual
 *    measured modulation (not a fixed tremolo) is re-imposed on the vocoder
 *    output, which the 33 ms LPC frames otherwise smear out. Ordinary R is a
 *    spectral (formant) effect and is handled in the LPC envelope reshape.
 *  - Plosives (Punch, Body, Snap, Decay): a 1 ms against 30 ms envelope onset
 *    detector, independent of the LPC frames, with voicing and high-band share
 *    measured at the burst. Punch lifts the synthesized output, Body adds its
 *    low band (never the microphone's, so pops and rumble are not boosted),
 *    Snap adds the microphone's own high-band burst blended with shaped noise.
 *  - Fricatives (Source, Colour, Blend, Mid, Sibilance): replaces or blends
 *    the unvoiced passthrough with envelope-following white or pink noise and
 *    shapes it with two overlapping bands, so no phoneme switching is needed.
 */

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace mdatb
{

struct ArticulationParams
{
    float rResonance = 0.0f;        // 0..1, rhotic F3 emphasis (LPC envelope)
    float trillDepth = 0.0f;        // 0..2, 1 = re-impose the measured trill once
    float trillSensitivity = 0.5f;  // 0..1
    float plosivePunch = 0.0f;      // 0..2
    float plosiveBody = 0.0f;       // 0..1
    float plosiveSnap = 0.0f;       // 0..1
    float plosiveDecayMs = 30.0f;   // 5..120
    int   fricativeSource = 0;      // 0 Mic, 1 White, 2 Pink, 3 Hybrid
    float noiseColour = 0.5f;       // 0 dark .. 1 bright, synthetic noise only
    float noiseBlend = 0.5f;        // Hybrid: 0 microphone .. 1 synthetic
    float midFricativeDb = 0.0f;    // -12..+12, F / SH / CH band
    float sibilanceDb = 0.0f;       // -12..+12, S / Z / TS band
    float sensitivity = 0.5f;       // 0..1, unvoiced and plosive detection

    bool temporalActive() const noexcept
    {
        return trillDepth > 0.0f || plosivePunch > 0.0f || plosiveBody > 0.0f || plosiveSnap > 0.0f;
    }
    bool fricativeActive() const noexcept
    {
        return fricativeSource != 0 || midFricativeDb != 0.0f || sibilanceDb != 0.0f;
    }
};

/** RBJ biquad, transposed direct form II. */
struct ArtBiquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() noexcept { z1 = z2 = 0.0f; }
    void design (int type, float f, float q, float sr) noexcept   // 0 LP, 1 HP, 2 BP (0 dB peak)
    {
        const float w = 6.28318530718f * std::min (f, 0.45f * sr) / sr, c = std::cos (w);
        const float al = std::sin (w) / (2.0f * q), a0 = 1.0f + al;
        if (type == 0)      { b0 = 0.5f * (1 - c) / a0; b1 = (1 - c) / a0; b2 = b0; }
        else if (type == 1) { b0 = 0.5f * (1 + c) / a0; b1 = -(1 + c) / a0; b2 = b0; }
        else                { b0 = al / a0; b1 = 0; b2 = -al / a0; }
        a1 = -2.0f * c / a0; a2 = (1 - al) / a0;
    }
    void designPeak (float f, float q, float db, float sr) noexcept
    {
        const float A = std::pow (10.0f, db / 40.0f), w = 6.28318530718f * std::min (f, 0.45f * sr) / sr;
        const float c = std::cos (w), al = std::sin (w) / (2.0f * q), a0 = 1.0f + al / A;
        b0 = (1 + al * A) / a0; b1 = -2 * c / a0; b2 = (1 - al * A) / a0; a1 = b1; a2 = (1 - al / A) / a0;
    }
    void designHighShelf (float f, float db, float sr) noexcept
    {
        const float A = std::pow (10.0f, db / 40.0f), w = 6.28318530718f * std::min (f, 0.45f * sr) / sr;
        const float c = std::cos (w), al = std::sin (w) * 0.70710678f, sq = 2.0f * std::sqrt (A) * al;
        const float a0 = (A + 1) - (A - 1) * c + sq;
        b0 = A * ((A + 1) + (A - 1) * c + sq) / a0; b1 = -2 * A * ((A - 1) + (A + 1) * c) / a0;
        b2 = A * ((A + 1) + (A - 1) * c - sq) / a0; a1 = 2 * ((A - 1) - (A + 1) * c) / a0;
        a2 = ((A + 1) - (A - 1) * c - sq) / a0;
    }
    float process (float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        if (std::fabs (z1) < 1.0e-20f) z1 = 0.0f;
        if (std::fabs (z2) < 1.0e-20f) z2 = 0.0f;
        return y;
    }
};

class Articulation
{
public:
    static constexpr int kControl = 8;   // control-rate decimation for the trill analysis
    // Trill Depth calibration: at 100% the output's 15-40 Hz level modulation
    // matches the voice's on test trills (the LPC frames otherwise leave
    // about a third of it).
    static constexpr float kTransfer = 1.6f;

    /** lookaheadSamples: how far the live modulator leads the delayed path. */
    void prepare (float sampleRate, int lookaheadSamples) noexcept
    {
        sr = sampleRate > 0.0f ? sampleRate : 44100.0f;
        // The live trill modulation is re-timed to the output: lookahead less
        // the envelope's own group delay (~3.75 ms for the 60 Hz pair).
        delayTicks = std::clamp ((int) std::lround (((float) lookaheadSamples - 0.00375f * sr) / (float) kControl),
                                 0, kRing - 1);
        holdTicks = (int) (0.060f * sr / (float) kControl);
        const float cr = sr / (float) kControl;
        const auto crCoef = [cr] (float ms) { return onePole (ms, cr); };
        for (auto* t : { &live, &voc })
        {
            t->env[0].design (0, 60.0f, 0.7071f, sr);
            t->env[1].design (0, 60.0f, 0.7071f, sr);
            t->trillBand.design (2, 25.0f, 0.9f, cr);
            t->syllableBand.design (2, 5.0f, 0.7f, cr);
        }
        energyCoef = crCoef (40.0f);
        confAttack = crCoef (15.0f);
        confRelease = crCoef (150.0f);
        smooth = coef (20.0f);
        fastAttack = coef (1.0f); fastRelease = fastAttack; slowCoef = coef (30.0f); lowCoef = coef (4.0f);
        blockLen = std::max (1, (int) (0.001f * sr));
        burstAttack = coef (0.3f);
        bandEnergy = coef (2.0f);
        refractory = (int) (0.040f * sr);
        bodyLow.design (0, 160.0f, 0.7071f, sr);
        for (auto& f : snapHigh) f.design (1, 2500.0f, 0.7071f, sr);
        for (auto& f : noiseHigh) f.design (1, 1800.0f, 0.7071f, sr);
        for (auto& f : snapNoise) f.design (1, 2500.0f, 0.7071f, sr);
        burstLow.design (0, 400.0f, 0.7071f, sr);
        burstHigh.design (1, 2500.0f, 0.7071f, sr);
        midBand.designPeak (2800.0f, 0.9f, 0.0f, sr);
        highBand.designHighShelf (5500.0f, 0.0f, sr);
        eqMid = eqHigh = 0.0f; eqCounter = 0;
        colourCoef = 1.0f - std::exp (-6.28318530718f * 3000.0f / sr);
        rmsCoef = coef (3.0f);
        normCoef = coef (150.0f);
        reset();
    }

    void reset() noexcept
    {
        for (auto* t : { &live, &voc })
        {
            t->env[0].reset(); t->env[1].reset(); t->trillBand.reset(); t->syllableBand.reset();
            t->trillEnergy = t->syllableEnergy = t->modDb = 0.0f; t->levelDb = -120.0f; t->phase = 0;
        }
        confidence = 0.0f; gainFrom = gainTo = trillGain = 1.0f;
        std::fill (std::begin (ring), std::end (ring), 0.0f); ringPos = 0; aboveTicks = 0;
        fastEnv = slowEnv = 0.0f; burst = env = 0.0f; sinceTrigger = refractory;
        std::fill (std::begin (histHigh), std::end (histHigh), 0.0f);
        std::fill (std::begin (histLow), std::end (histLow), 0.0f);
        histPos = blockCount = 0; blockHigh = blockLow = 0.0f; lowFast = fastPow = lowPow = slowPow = 0.0f;
        lowE = highE = totalE = 0.0f; voicing = 0.0f; highShare = 0.0f;
        bodyLow.reset(); for (auto& f : snapHigh) f.reset();
        for (auto& f : noiseHigh) f.reset();
        for (auto& f : snapNoise) f.reset();
        burstLow.reset(); burstHigh.reset();
        midBand.reset(); highBand.reset();
        pink0 = pink1 = pink2 = colourLp = 0.0f; micRms = 0.0f; noiseNorm = snapNorm = 0.05f; snapRms = 0.0f;
        cur = target;
        mixMic = target.fricativeSource == 0 || target.fricativeSource == 3 ? 1.0f : 0.0f;
        mixWhite = mixPink = 0.0f;
    }

    void setParams (const ArticulationParams& p) noexcept
    {
        const auto c = [] (float v, float lo, float hi, float d) { return std::isfinite (v) ? std::clamp (v, lo, hi) : d; };
        target.rResonance = c (p.rResonance, 0, 1, 0);
        target.trillDepth = c (p.trillDepth, 0, 2, 0);
        target.trillSensitivity = c (p.trillSensitivity, 0, 1, 0.5f);
        target.plosivePunch = c (p.plosivePunch, 0, 2, 0);
        target.plosiveBody = c (p.plosiveBody, 0, 1, 0);
        target.plosiveSnap = c (p.plosiveSnap, 0, 1, 0);
        target.plosiveDecayMs = c (p.plosiveDecayMs, 5, 120, 30);
        target.fricativeSource = std::clamp (p.fricativeSource, 0, 3);
        target.noiseColour = c (p.noiseColour, 0, 1, 0.5f);
        target.noiseBlend = c (p.noiseBlend, 0, 1, 0.5f);
        target.midFricativeDb = c (p.midFricativeDb, -12, 12, 0);
        target.sibilanceDb = c (p.sibilanceDb, -12, 12, 0);
        target.sensitivity = c (p.sensitivity, 0, 1, 0.5f);
        burstRelease = coef (target.plosiveDecayMs);
        cur.sensitivity = target.sensitivity;
        cur.fricativeSource = target.fricativeSource;
    }

    const ArticulationParams& params() const noexcept { return target; }

    /** Runs the per-sample stages while the target or its smoothed value is
        non-neutral. When both are neutral the caller skips this object and the
        signal path is untouched. */
    bool temporalRunning() const noexcept
    {
        return target.temporalActive() || cur.trillDepth > 1.0e-5f || cur.plosivePunch > 1.0e-5f
            || cur.plosiveBody > 1.0e-5f || cur.plosiveSnap > 1.0e-5f;
    }
    bool fricativeRunning() const noexcept
    {
        return target.fricativeActive() || std::abs (cur.midFricativeDb) > 1.0e-4f
            || std::abs (cur.sibilanceDb) > 1.0e-4f || mixMic < 0.99999f;
    }

    /** Live (undelayed) modulator: trill detection, which leads the audio. */
    void analyseLive (float x) noexcept
    {
        float depth, ratio;
        if (! track (live, x, depth, ratio)) return;
        ring[ringPos] = live.modDb;
        ringPos = (ringPos + 1) % kRing;
        const float sens = cur.trillSensitivity;
        const float threshold = 6.0f - 5.0f * sens;                 // modulation depth, dB peak
        // Voiced and sustained for 60 ms: an onset from silence is not a trill.
        aboveTicks = live.levelDb > -50.0f + 10.0f * (1.0f - sens) ? aboveTicks + 1 : 0;
        const float levelOk = aboveTicks > holdTicks ? 1.0f : 0.0f;
        const float t = std::clamp ((depth - 0.6f * threshold) / (0.6f * threshold), 0.0f, 1.0f);
        const float dominance = std::clamp (ratio - 1.0f, 0.0f, 1.0f);   // trill band over syllable band
        const float want = t * t * (3 - 2 * t) * dominance * levelOk;
        confidence += (want > confidence ? confAttack : confRelease) * (want - confidence);
    }

    float trillConfidence() const noexcept { return confidence; }
    float plosiveEnvelope() const noexcept { return env; }
    float trillGainNow() const noexcept { return trillGain; }
    float alignedModDb() const noexcept { return ring[(ringPos + kRing - 1 - delayTicks) % kRing]; }

    /** Delayed modulator: plosive detection and the aligned trill modulation.
        Call once per sample before shapeVoiced / snap. */
    void analyseDelayed (float o) noexcept
    {
        step (cur.trillDepth, target.trillDepth);
        step (cur.trillSensitivity, target.trillSensitivity);
        step (cur.plosivePunch, target.plosivePunch);
        step (cur.plosiveBody, target.plosiveBody);
        step (cur.plosiveSnap, target.plosiveSnap);

        // Plosive onset, read in the band above 2.5 kHz: a stop closure is
        // silent there (even under a B's voice bar), and the burst jumps out
        // of that silence well above the recent level and steeply (x2.5
        // within ~10 ms).
        const float l = burstLow.process (o), h = burstHigh.process (o);
        // 1 ms RMS rather than peak envelopes: steady noise (a held SH or S)
        // then reads as steady instead of as a string of random bursts.
        fastPow += fastAttack * (h * h - fastPow);
        lowPow += lowCoef * (l * l - lowPow);   // 4 ms: spans glottal pulses
        slowPow += slowCoef * (h * h - slowPow);
        fastEnv = std::sqrt (fastPow); lowFast = std::sqrt (lowPow);
        lowE += bandEnergy * (l * l - lowE);
        highE += bandEnergy * (h * h - highE);
        totalE += bandEnergy * (o * o - totalE);
        const float ratioOn = 4.0f * std::exp2 (-2.0f * (cur.sensitivity - 0.5f));
        // "Before" is the loudest 1 ms block 3-12 ms ago, so a periodic
        // glottal pulse always finds its predecessor; a burst after a closure
        // does not.
        blockHigh = std::max (blockHigh, fastEnv); blockLow = std::max (blockLow, lowFast);
        if (++blockCount >= blockLen)
        {
            blockCount = 0;
            histHigh[histPos] = blockHigh; histLow[histPos] = blockLow; histPos = (histPos + 1) % kHist;
            blockHigh = blockLow = 0.0f;
        }
        float before = 0.0f, lowBefore = 0.0f;
        for (int b = 3; b <= 12; ++b)
        {
            const int i = (histPos + kHist - b) % kHist;
            before = std::max (before, histHigh[i]); lowBefore = std::max (lowBefore, histLow[i]);
        }
        // Each reopening of a tongue trill is a small burst too; while a trill
        // is detected those belong to the trill, not to a plosive.
        if (++sinceTrigger > refractory && confidence < 0.3f
            && fastEnv > 0.002f && fastEnv > ratioOn * slowEnv && fastEnv > 2.5f * before)
        {
            sinceTrigger = 0;
            const float tot = std::max (totalE, 1.0e-12f);
            const float share = std::clamp (highE / tot, 0.0f, 1.0f);
            // A burst changes the spectrum: the high band jumps far more than
            // the band below 400 Hz. A vowel onset, even from silence and even
            // EE, raises both together, so its shape stays the same.
            const float floorLevel = 0.002f;   // rises are measured from the detection floor
            const float riseHigh = std::log (std::max (fastEnv, floorLevel) / std::max (before, floorLevel));
            const float riseLow = std::log (std::max (lowFast, floorLevel) / std::max (lowBefore, floorLevel));
            if (riseHigh - riseLow > 0.69f)   // > 6 dB more
            {
                burst = 1.0f;
                voicing = std::clamp (lowE / tot, 0.0f, 1.0f);
                highShare = share;
            }
        }
        slowEnv = std::sqrt (slowPow);
        env += (burst > env ? burstAttack : burstRelease) * (burst - env);
        burst -= burstRelease * burst;
        if (env < 1.0e-9f) env = 0.0f;
        if (burst < 1.0e-9f) burst = 0.0f;
    }

    /** Vocoder output, after the LPC synthesis: trill and plosive shaping. */
    float shapeVoiced (float y) noexcept
    {
        const float b = bodyLow.process (y);
        // Trill transfer: the vocoder's own (frame-smeared) 15-40 Hz
        // modulation is measured and topped up to Depth x the voice's.
        float depth, ratio;
        if (track (voc, y, depth, ratio))
        {
            const float mic = ring[(ringPos + kRing - 1 - delayTicks) % kRing];
            const float d = cur.trillDepth;
            // Above 100% the exaggeration grows more gently (200% ~ 1.35x the transfer).
            const float scale = d <= 1.0f ? d : 1.0f + 0.35f * (d - 1.0f);
            const float db = std::clamp (confidence * (kTransfer * scale * mic - std::min (d, 1.0f) * voc.modDb), -30.0f, 9.0f);
            gainFrom = gainTo;
            gainTo = std::pow (10.0f, 0.05f * db);
        }
        trillGain = gainFrom + (gainTo - gainFrom) * (float) (voc.phase + 1) / (float) kControl;
        y *= trillGain;
        const float e = env;
        y *= 1.0f + 0.5f * cur.plosivePunch * e;   // up to +6 dB at 200%
        y += cur.plosiveBody * e * (0.5f + 0.5f * voicing) * 3.0f * b;
        return y;
    }

    /** High-band burst from the delayed microphone and envelope-shaped noise. */
    float snap (float o) noexcept
    {
        const float s = snapHigh[1].process (snapHigh[0].process (o));
        snapRms += rmsCoef * (s * s - snapRms);
        const float n = snapNoise[1].process (snapNoise[0].process (white()));
        snapNorm += normCoef * (n * n - snapNorm);
        const float synthetic = n * std::sqrt (snapRms / std::max (snapNorm, 1.0e-9f));
        const float amount = cur.plosiveSnap * env * (0.5f + 0.5f * std::sqrt (highShare)) * 6.0f;
        return amount * (0.6f * s + 0.4f * synthetic);
    }

    /** Unvoiced passthrough: micBand is the existing high-passed microphone
        band (already gated and scaled by the caller). */
    float fricative (float micBand) noexcept
    {
        step (cur.noiseColour, target.noiseColour);
        step (cur.noiseBlend, target.noiseBlend);
        stepDb (cur.midFricativeDb, target.midFricativeDb);
        stepDb (cur.sibilanceDb, target.sibilanceDb);
        const int src = target.fricativeSource;
        const float wantMic = src == 0 ? 1.0f : src == 3 ? 1.0f - cur.noiseBlend : 0.0f;
        const float wantWhite = src == 1 ? 1.0f : src == 3 ? 0.5f * cur.noiseBlend : 0.0f;
        const float wantPink = src == 2 ? 1.0f : src == 3 ? 0.5f * cur.noiseBlend : 0.0f;
        mixMic += smooth * (wantMic - mixMic);
        mixWhite += smooth * (wantWhite - mixWhite);
        mixPink += smooth * (wantPink - mixPink);

        // Synthetic noise follows the microphone band's own envelope, so it is
        // only as loud and as long as the fricative actually performed.
        micRms += rmsCoef * (micBand * micBand - micRms);
        const float w = white();
        const float pk = pink (w);
        float n = mixWhite * w + mixPink * pk;
        colourLp += colourCoef * (n - colourLp);
        n = colourLp + 2.0f * cur.noiseColour * (n - colourLp);   // 0.5 = flat
        n = noiseHigh[1].process (noiseHigh[0].process (n));
        noiseNorm += normCoef * (n * n - noiseNorm);
        const float synth = n * std::sqrt (micRms / std::max (noiseNorm, 1.0e-9f));
        float x = mixMic * micBand + synth;

        // Overlapping bands rather than phoneme decisions: a bell for F / SH /
        // CH energy and a shelf for S / Z / TS energy, both always running.
        if (++eqCounter >= 16)
        {
            eqCounter = 0;
            if (cur.midFricativeDb != eqMid) { eqMid = cur.midFricativeDb; midBand.designPeak (2800.0f, 0.9f, eqMid, sr); }
            if (cur.sibilanceDb != eqHigh) { eqHigh = cur.sibilanceDb; highBand.designHighShelf (5500.0f, eqHigh, sr); }
        }
        return highBand.process (midBand.process (x));
    }

private:
    struct Tracker
    {
        ArtBiquad env[2], trillBand, syllableBand;
        float trillEnergy = 0.0f, syllableEnergy = 0.0f, modDb = 0.0f, levelDb = -120.0f;
        int phase = 0;
    };

    // Fast level envelope, its dB value at control rate, and the energy of
    // its 15-40 Hz and 2-10 Hz modulation bands. Returns true on a control tick.
    bool track (Tracker& t, float x, float& depth, float& ratio) noexcept
    {
        const float p = t.env[1].process (t.env[0].process (x * x));
        if (++t.phase < kControl) return false;
        t.phase = 0;
        t.levelDb = 10.0f * std::log10 (std::max (p, 1.0e-12f));
        const float lv = std::max (t.levelDb, -70.0f);
        t.modDb = t.trillBand.process (lv);
        const float s = t.syllableBand.process (lv);
        t.trillEnergy += energyCoef * (t.modDb * t.modDb - t.trillEnergy);
        t.syllableEnergy += energyCoef * (s * s - t.syllableEnergy);
        depth = std::sqrt (2.0f * t.trillEnergy);
        ratio = t.trillEnergy / std::max (t.syllableEnergy, 0.05f);
        return true;
    }

    void step (float& v, float t) noexcept { v += smooth * (t - v); if (std::abs (t - v) < 1.0e-6f) v = t; }
    void stepDb (float& v, float t) noexcept { v += smooth * (t - v); if (std::abs (t - v) < 1.0e-5f) v = t; }

    float white() noexcept
    {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        return ((float) (seed >> 8) * (1.0f / 8388608.0f) - 1.0f) * 1.7320508f;
    }
    float pink (float w) noexcept   // Paul Kellett's economy filter
    {
        pink0 = 0.99765f * pink0 + w * 0.0990460f;
        pink1 = 0.96300f * pink1 + w * 0.2965164f;
        pink2 = 0.57000f * pink2 + w * 1.0526913f;
        return 0.25f * (pink0 + pink1 + pink2 + w * 0.1848f);
    }

    static float onePole (float ms, float rate) noexcept
    {
        const float n = ms * 0.001f * rate;
        return n < 1.0f ? 1.0f : 1.0f - std::exp (-1.0f / n);
    }
    float coef (float ms) const noexcept { return onePole (ms, sr); }

    float sr = 44100.0f;
    ArticulationParams target, cur;
    Tracker live, voc;
    static constexpr int kRing = 512;
    float ring[kRing] {};
    int ringPos = 0, delayTicks = 0, holdTicks = 0, aboveTicks = 0;
    float eqMid = 0.0f, eqHigh = 0.0f;
    int eqCounter = 0;
    float energyCoef = 0, confAttack = 0, confRelease = 0, smooth = 0;
    float confidence = 0, gainFrom = 1, gainTo = 1, trillGain = 1;
    float fastAttack = 0, fastRelease = 0, slowCoef = 0, burstAttack = 0, burstRelease = 0, bandEnergy = 0;
    float fastEnv = 0, slowEnv = 0, burst = 0, env = 0, lowE = 0, highE = 0, totalE = 0, voicing = 0, highShare = 0;
    int refractory = 0, sinceTrigger = 0;
    static constexpr int kHist = 16;
    float histHigh[kHist] {}, histLow[kHist] {}, blockHigh = 0.0f, blockLow = 0.0f;
    int histPos = 0, blockCount = 0, blockLen = 48;
    float lowFast = 0.0f, fastPow = 0.0f, lowPow = 0.0f, slowPow = 0.0f, lowCoef = 0.0f;

    ArtBiquad bodyLow, snapHigh[2], noiseHigh[2], snapNoise[2], burstLow, burstHigh, midBand, highBand;
    float colourCoef = 0, colourLp = 0, rmsCoef = 0, normCoef = 0, micRms = 0, noiseNorm = 0.05f, snapNorm = 0.05f, snapRms = 0;
    float pink0 = 0, pink1 = 0, pink2 = 0;
    float mixMic = 1, mixWhite = 0, mixPink = 0;
    std::uint32_t seed = 0x1234567u;
};

} // namespace mdatb
