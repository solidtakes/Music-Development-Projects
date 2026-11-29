#include "TalkBoxCore.h"

namespace mdatb
{

//==============================================================================
void Biquad::setLowpass (float freq, float q, float srate) noexcept
{
    const float w0 = kTwoPi * freq / srate;
    const float cw = std::cos (w0);
    const float alpha = std::sin (w0) / (2.0f * q);
    const float a0 = 1.0f + alpha;
    b0 = ((1.0f - cw) * 0.5f) / a0;
    b1 = (1.0f - cw) / a0;
    b2 = b0;
    a1 = (-2.0f * cw) / a0;
    a2 = (1.0f - alpha) / a0;
}

void Biquad::setHighpass (float freq, float q, float srate) noexcept
{
    const float w0 = kTwoPi * freq / srate;
    const float cw = std::cos (w0);
    const float alpha = std::sin (w0) / (2.0f * q);
    const float a0 = 1.0f + alpha;
    b0 = ((1.0f + cw) * 0.5f) / a0;
    b1 = -(1.0f + cw) / a0;
    b2 = b0;
    a1 = (-2.0f * cw) / a0;
    a2 = (1.0f - alpha) / a0;
}

void Biquad::setLowShelf (float freq, float gain, float srate) noexcept
{
    const float a = std::sqrt (gain);
    const float w0 = kTwoPi * freq / srate;
    const float cw = std::cos (w0);
    const float alpha = std::sin (w0) * 0.70710678f;
    const float beta = 2.0f * std::sqrt (a) * alpha;
    const float ap1 = a + 1.0f;
    const float am1 = a - 1.0f;
    const float a0 = ap1 + am1 * cw + beta;
    b0 = (a * (ap1 - am1 * cw + beta)) / a0;
    b1 = (2.0f * a * (am1 - ap1 * cw)) / a0;
    b2 = (a * (ap1 - am1 * cw - beta)) / a0;
    a1 = (-2.0f * (am1 + ap1 * cw)) / a0;
    a2 = (ap1 + am1 * cw - beta) / a0;
}

//==============================================================================
/** Coefficient for a one-pole smoother with the given time constant. */
static float onePoleCoef (float ms, float sampleRate) noexcept
{
    const float samples = ms * 0.001f * sampleRate;
    if (samples < 1.0f)
        return 1.0f;
    return 1.0f - std::exp (-1.0f / samples);
}

static float dbToGain (float db) noexcept
{
    return std::pow (10.0f, db * 0.05f);
}

//==============================================================================
void LowEnd::prepare (float sampleRate) noexcept
{
    sr = sampleRate > 0.0f ? sampleRate : 44100.0f;
    dcR = 1.0f - kTwoPi * kLowEndDcHz / sr;
    current = -1.0f;
    reset();
}

void LowEnd::reset() noexcept
{
    shelf.reset();
    dcX1 = dcY1 = 0.0f;
}

bool LowEnd::setAmount (float amount) noexcept
{
    if (amount < 0.0f) amount = 0.0f;
    if (amount > 1.0f) amount = 1.0f;

    if (amount != current)
    {
        const bool wasActive = current > 0.0f;

        // Linear in amplitude rather than in decibels. That was originally a
        // constraint of the embedded target this stage came from, but it is
        // kept here so the knob taper and the published response table still
        // describe the same filter.
        const float gain = 1.0f + amount * (kLowEndMaxGain - 1.0f);
        shelf.setLowShelf (kLowEndHz, gain, sr);
        current = amount;

        if (! wasActive)
            reset();
    }

    return current > 0.0f;
}

float LowEnd::process (float x) noexcept
{
    const float s = shelf.process (x);
    const float y = s - dcX1 + dcR * dcY1;

    dcX1 = s;
    dcY1 = y;
    if (std::fabs (dcX1) < 1.0e-20f) dcX1 = 0.0f;
    if (std::fabs (dcY1) < 1.0e-20f) dcY1 = 0.0f;

    return y;
}

//==============================================================================
void Unvoiced::prepare (float sampleRate)
{
    const float srate = sampleRate > 0.0f ? sampleRate : 44100.0f;

    unsigned int len = (unsigned int) (kUvLookaheadMs * 0.001f * srate);
    if (len < 1) len = 1;

    low.setLowpass (kUvLowHz, 0.70711f, srate);
    high[0].setHighpass (kUvHighHz, kButterQ0, srate);
    high[1].setHighpass (kUvHighHz, kButterQ1, srate);
    pass[0].copyCoeffs (high[0]);
    pass[1].copyCoeffs (high[1]);

    bandCoef = onePoleCoef (kUvBandMs, srate);
    attackCoef = onePoleCoef (kUvAttackMs, srate);
    releaseCoef = onePoleCoef (kUvReleaseMs, srate);
    holdSamples = (unsigned int) (kUvHoldMs * 0.001f * srate);
    carrierCoef = onePoleCoef (kUvCarLevelMs, srate);
    carrierAttackCoef = onePoleCoef (kUvCarAttackMs, srate);
    carrierReleaseCoef = onePoleCoef (kUvCarReleaseMs, srate);

    delayLen = len;
    delayMod.assign (len, 0.0f);
    delayCar.assign (len, 0.0f);
    delayPos = 0;
    running = false;

    reset();
}

void Unvoiced::reset() noexcept
{
    low.reset();
    high[0].reset();
    high[1].reset();
    pass[0].reset();
    pass[1].reset();

    lowEnergy = highEnergy = 0.0f;
    gate = 0.0f;
    holdCounter = 0;
    latched = false;

    carrierEnergy = 0.0f;
    carrierGateValue = 0.0f;
    carrierLatched = false;
}

void Unvoiced::resetAll() noexcept
{
    std::fill (delayMod.begin(), delayMod.end(), 0.0f);
    std::fill (delayCar.begin(), delayCar.end(), 0.0f);
    delayPos = 0;
    reset();
}

float Unvoiced::detect (float mono) noexcept
{
    const float lowBand = low.process (mono);
    const float highBand = high[1].process (high[0].process (mono));

    lowEnergy += bandCoef * (lowBand * lowBand - lowEnergy);
    highEnergy += bandCoef * (highBand * highBand - highEnergy);

    if (latched)
    {
        if (highEnergy < floorEnergy * 0.5f || highEnergy < offRatio * lowEnergy)
            latched = false;
    }
    else if (highEnergy > floorEnergy && highEnergy > onRatio * lowEnergy)
    {
        latched = true;
    }

    if (latched)
    {
        holdCounter = holdSamples;
        gate += attackCoef * (1.0f - gate);
    }
    else if (holdCounter > 0)
    {
        --holdCounter;
    }
    else
    {
        gate -= releaseCoef * gate;
        if (gate < 1.0e-20f) gate = 0.0f;
    }

    return gate;
}

float Unvoiced::carrierGate (float energy) noexcept
{
    carrierEnergy += carrierCoef * (energy - carrierEnergy);

    if (carrierLatched)
    {
        if (carrierEnergy < kUvCarFloor * 0.5f) carrierLatched = false;
    }
    else if (carrierEnergy > kUvCarFloor)
    {
        carrierLatched = true;
    }

    if (carrierLatched)
    {
        carrierGateValue += carrierAttackCoef * (1.0f - carrierGateValue);
    }
    else
    {
        carrierGateValue -= carrierReleaseCoef * carrierGateValue;
        if (carrierGateValue < 1.0e-20f) carrierGateValue = 0.0f;
    }

    return carrierGateValue;
}

void Unvoiced::delay (float modIn, float carIn, float& modOut, float& carOut) noexcept
{
    const unsigned int p = delayPos;

    modOut = delayMod[p];
    carOut = delayCar[p];

    delayMod[p] = modIn;
    delayCar[p] = carIn;

    delayPos = (p + 1u) % delayLen;
}

float Unvoiced::band (float x) noexcept
{
    return pass[1].process (pass[0].process (x));
}

//==============================================================================
void TalkBoxCore::prepare (double sampleRate)
{
    srTrue = sampleRate > 0.0 ? (float) sampleRate : 44100.0f;

    float fs = srTrue;
    if (fs < 8000.0f)  fs = 8000.0f;
    if (fs > 96000.0f) fs = 96000.0f;
    sr = fs;

    const bool fullRate = profile == Profile::nuVo;
    const int capacity = fullRate ? 2 * kBufMax : kBufMax;
    car0.assign (capacity, 0.0f);
    car1.assign (capacity, 0.0f);
    buf0.assign (capacity, 0.0f);
    buf1.assign (capacity, 0.0f);
    window.assign (capacity, 0.0f);

    int n = (int) (0.01633f * fs);
    if (n > kBufMax) n = kBufMax;
    if (n < 1) n = 1;
    N = 0;             // force the window to be built
    rebuildWindow (fullRate ? 2 * n : n);

    if (fullRate)
    {
        preEmphasis = std::exp (-kTwoPi * 30.0f / srTrue);
        // Ease the nasal region in the voice sent to the predictor. The dry
        // voice, unvoiced detector and lattice output do not pass through it.
        const float w = kTwoPi * std::min (1200.0f, 0.45f * srTrue) / srTrue;
        const float amplitude = std::sqrt (dbToGain (-2.0f));
        const float alpha = std::sin (w) / (2.0f * 0.70f);
        const float a0 = 1.0f + alpha / amplitude;
        analysisContour.b0 = (1.0f + alpha * amplitude) / a0;
        analysisContour.a1 = analysisContour.b1 = -2.0f * std::cos (w) / a0;
        analysisContour.b2 = (1.0f - alpha * amplitude) / a0;
        analysisContour.a2 = (1.0f - alpha / amplitude) / a0;
        // A Gaussian autocorrelation lag window broadens overly narrow
        // envelope peaks before Durbin solves the lattice coefficients.
        buildLagWindow (0.5f);
        fricTrimCoef = 1.0f - std::exp (-1.0f / (0.020f * srTrue));
    }

    // TalkBox runs its LPC at half the real rate, NuVo at the real rate.
    lpcRate = fullRate ? srTrue : 0.5f * srTrue;
    hopSeconds = 0.5f * (float) N / lpcRate;
    prepareTuning();

    uv.prepare (srTrue);
    lowEnd.prepare (srTrue);
    art.prepare (srTrue, uv.lookaheadSamples());

    reset();
}

void TalkBoxCore::prepareTuning()
{
    {
        envCos.assign (2 * kEnvBins, 0.0f);
        envSin.assign (2 * kEnvBins, 0.0f);
        for (int b = 0; b < 2 * kEnvBins; ++b)
        {
            const double phase = 3.14159265358979323846 * (double) b / (double) kEnvBins;
            envCos[(size_t) b] = (float) std::cos (phase);
            envSin[(size_t) b] = (float) std::sin (phase);
        }
        envLog.assign (kEnvBins + 1, 0.0f);
        envTmp.assign (kEnvBins + 1, 0.0f);
        envEq.assign (kEnvBins + 1, 0.0f);
        eqBuilt = Tuning {};   // matches the all-zero curve
    }
}

void TalkBoxCore::rebuildWindow (int n)
{
    if (n == N)
        return;

    N = n;
    const float dp = kTwoPi / (float) N;
    float p = 0.0f;
    for (int i = 0; i < N; ++i)
    {
        window[(size_t) i] = 0.5f - 0.5f * std::cos (p);
        p += dp;
    }
}

void TalkBoxCore::reset()
{
    pos = K = 0;
    emphasis = 0.0f;
    fx = 0.0f;
    analysisContour.reset();

    u0 = u1 = u2 = u3 = u4 = 0.0f;
    d0 = d1 = d2 = d3 = d4 = 0.0f;

    std::fill (buf0.begin(), buf0.end(), 0.0f);
    std::fill (buf1.begin(), buf1.end(), 0.0f);
    std::fill (car0.begin(), car0.end(), 0.0f);
    std::fill (car1.begin(), car1.end(), 0.0f);

    uv.resetAll();
    lowEnd.reset();

    tuning = tuningTarget;
    fricTrim = fricTrimTarget;
    shapeAverageValid = false;
    previousOrder = 0;
    rhoticScore = 0.0f;
    art.reset();
}

void TalkBoxCore::buildLagWindow (float) noexcept
{
    // The Alpha 0.5.3 window, unchanged.
    for (size_t i = 1; i < lagWindow.size(); ++i)
    {
        const float lag = kTwoPi * 20.0f * (float) i / srTrue;
        lagWindow[i] = std::exp (-0.5f * lag * lag);
    }
}

bool TalkBoxCore::reshapeActive() const noexcept
{
    return tuning.width != 0.5f || tuning.nasalDb != 0.0f || tuning.tiltDbOct != 0.0f || tuning.shiftSemis != 0.0f
        || tuning.resonance != 0.5f || tuning.presenceDb != 0.0f;
}

void TalkBoxCore::advanceTuning() noexcept
{
    // Once per LPC frame: move most of the way to the target, snap when close.
    const auto step = [] (float& v, float target, float snap)
    {
        v += 0.6f * (target - v);
        if (std::abs (target - v) < snap) v = target;
    };
    step (tuning.width, tuningTarget.width, 1.0e-4f);
    step (tuning.nasalDb, tuningTarget.nasalDb, 1.0e-3f);
    step (tuning.tiltDbOct, tuningTarget.tiltDbOct, 1.0e-3f);
    step (tuning.shiftSemis, tuningTarget.shiftSemis, 1.0e-3f);
    step (tuning.resonance, tuningTarget.resonance, 1.0e-4f);
    step (tuning.presenceDb, tuningTarget.presenceDb, 1.0e-3f);
    step (tuning.rhotic, tuningTarget.rhotic, 1.0e-4f);
    tuning.response = tuningTarget.response;
    tuning.smoothing = tuningTarget.smoothing;
}

// Reshapes the all-pole envelope Durbin just fitted, then refits it. The model
// spectrum G^2 / |A|^2 is sampled on a uniform grid, edited in the log domain
// (shift, contrast, EQ), turned back into an autocorrelation by a cosine
// transform and solved again. The edited spectrum is strictly positive, so
// the autocorrelation stays positive definite and Durbin returns |k| < 1;
// the existing 0.995 clamp still applies. Frame power is preserved, so the
// controls change tone rather than level.
bool TalkBoxCore::reshapeEnvelope (const float* r, int o, float* k, float* g) noexcept
{
    constexpr int M = kEnvBins;
    float a[kNuVoOrdMax], t[kNuVoOrdMax], rr[kNuVoOrdMax];

    // Reflection coefficients back to the direct-form predictor.
    a[0] = 1.0f;
    for (int i = 1; i <= o; ++i)
    {
        for (int j = 1; j < i; ++j) t[j] = a[j] + k[i] * a[i - j];
        for (int j = 1; j < i; ++j) a[j] = t[j];
        a[i] = k[i];
    }

    // Formant Width: evaluating A(z / gamma) moves every resonance's
    // bandwidth by the same number of hertz, -80 Hz at 0% to +400 Hz at 100%.
    const float widen = tuning.width >= 0.5f ? 800.0f * (tuning.width - 0.5f)
                                             : 160.0f * (tuning.width - 0.5f);
    const float gamma = std::exp (-3.14159265f * widen / lpcRate);
    float radius = 1.0f;
    for (int j = 1; j <= o; ++j) { radius *= gamma; a[j] *= radius; }

    const float logGain = std::log (std::max ((*g) * (*g), 1.0e-30f));
    for (int b = 0; b <= M; ++b)
    {
        float re = 0.0f, im = 0.0f;
        int index = 0;
        for (int j = 0; j <= o; ++j)
        {
            re += a[j] * envCos[(size_t) index];
            im += a[j] * envSin[(size_t) index];
            index += b;
            if (index >= 2 * M) index -= 2 * M;
        }
        envLog[(size_t) b] = logGain - std::log (std::max (re * re + im * im, 1.0e-30f));
    }

    // Alpha 0.6.1 R Resonance. English R is marked by F3 dropping towards F2
    // (about 1.6-2.0 kHz, F3-F2 under ~800 Hz), unlike any plain vowel. The
    // first three prominent peaks of this frame's envelope give a rhotic
    // likelihood; only in proportion to it is F3 pulled further down towards
    // F2 and given extra prominence. Non-rhotic vowels are left alone.
    const float binHz = 0.5f * lpcRate / (float) M;
    float rAmount = 0.0f, f2 = 0.0f, f3 = 0.0f, f3t = 0.0f, fEnd = 0.0f;
    if (tuning.rhotic > 0.0f)
    {
        float peaks[3];
        int count = 0;
        const int span = std::max (1, (int) (150.0f / binHz));
        const int lo = std::max (span, (int) (200.0f / binHz)), hi = std::min (M - span, (int) (4200.0f / binHz));
        for (int b = lo; b <= hi && count < 3; ++b)
        {
            const float v = envLog[(size_t) b];
            float lowest = v;
            bool isPeak = v > envLog[(size_t) b - 1] && v >= envLog[(size_t) b + 1];
            for (int j = b - span; isPeak && j <= b + span; ++j)
            {
                isPeak = envLog[(size_t) j] <= v;
                lowest = std::min (lowest, envLog[(size_t) j]);
            }
            if (isPeak && v - lowest > 0.5f) { peaks[count++] = (float) b * binHz; b += span; }
        }
        float score = 0.0f;
        if (count == 3)
        {
            f2 = peaks[1]; f3 = peaks[2];
            score = std::clamp ((2400.0f - f3) / 500.0f, 0.0f, 1.0f)
                  * std::clamp ((1000.0f - (f3 - f2)) / 400.0f, 0.0f, 1.0f);
        }
        rhoticScore += 0.5f * (score - rhoticScore);
        rAmount = count == 3 ? tuning.rhotic * rhoticScore : 0.0f;
        if (rAmount > 1.0e-3f)
        {
            f3t = std::max (f2 + 120.0f, f3 - rAmount * (0.5f * (f3 - f2) + 150.0f));
            fEnd = std::max (f3 + 300.0f, std::min (4500.0f, 0.45f * lpcRate));
        }
        else rAmount = 0.0f;
    }
    if (! reshapeActive() && rAmount <= 0.0f)
        return false;   // nothing to change: keep the plain fit untouched

    // Formant shift resamples the envelope in frequency; the carrier is untouched.
    const float ratio = std::exp2 (tuning.shiftSemis / 12.0f);
    const float beta = std::exp2 (2.0f * (tuning.resonance - 0.5f));
    // Tilt, Nasal and Presence form one EQ curve (natural-log power units),
    // rebuilt only when one of them moves.
    if (tuning.tiltDbOct != eqBuilt.tiltDbOct || tuning.nasalDb != eqBuilt.nasalDb
        || tuning.presenceDb != eqBuilt.presenceDb)
    {
        const float ln10over10 = 0.230258509f;
        for (int b = 0; b <= M; ++b)
        {
            const float hz = std::max ((float) b * binHz, 50.0f);
            const float octaves = std::log2 (hz / 1000.0f);
            const float nasal = std::log2 (hz / 1100.0f) / 0.5f;
            const float presence = std::log2 (hz / 3500.0f) / 0.6f;
            const float db = tuning.tiltDbOct * octaves
                           + tuning.nasalDb * std::exp (-0.5f * nasal * nasal)
                           + tuning.presenceDb * std::exp (-0.5f * presence * presence);
            envEq[(size_t) b] = db * ln10over10;
        }
        eqBuilt = tuning;
    }
    float peak = -1.0e30f;
    for (int b = 0; b <= M; ++b)
    {
        float source = (float) b / ratio;
        if (rAmount > 0.0f)
        {
            // Piecewise-linear warp: F2 fixed, F3 moved down to f3t, the
            // region above stretched back to fEnd so nothing else moves.
            const float f = (float) b * binHz;
            float from = f;
            if (f > f2 && f <= f3t) from = f2 + (f - f2) * (f3 - f2) / (f3t - f2);
            else if (f > f3t && f < fEnd) from = f3 + (f - f3t) * (fEnd - f3) / (fEnd - f3t);
            source = from / binHz / ratio;
        }
        float v;
        if (source >= (float) M) v = envLog[(size_t) M];
        else
        {
            const int i0 = (int) source;
            const float frac = source - (float) i0;
            v = envLog[(size_t) i0] + frac * (envLog[(size_t) i0 + 1] - envLog[(size_t) i0]);
        }
        v *= beta;  // Resonance scales the peak-to-valley contrast in dB
        if (rAmount > 0.0f)
        {
            const float d = std::log2 (std::max ((float) b * binHz, 50.0f) / f3t) / 0.15f;
            v += rAmount * 1.38f * std::exp (-0.5f * d * d);   // up to +6 dB on the lowered F3
        }

        v += envEq[(size_t) b];
        envTmp[(size_t) b] = v;
        peak = std::max (peak, v);
    }

    for (int b = 0; b <= M; ++b)
        envTmp[(size_t) b] = std::exp (envTmp[(size_t) b] - peak) * (b == 0 || b == M ? 1.0f : 2.0f);
    for (int m = 0; m <= o; ++m)
    {
        float sum = 0.0f;
        int index = 0;
        for (int b = 0; b <= M; ++b)
        {
            sum += envTmp[(size_t) b] * envCos[(size_t) index];
            index += m;
            if (index >= 2 * M) index -= 2 * M;
        }
        rr[m] = sum;
    }
    if (! (rr[0] > 0.0f) || ! std::isfinite (rr[0])) return false;  // keep the plain fit

    const float scale = r[0] / rr[0];
    for (int m = 0; m <= o; ++m) rr[m] *= scale;
    rr[0] *= 1.0015f;
    lpcDurbin<true> (rr, o, k, g);
    return true;
}

void TalkBoxCore::setParams (const Params& p)
{
    // Upstream tapers, unchanged.
    wet = 0.5f * p.wet * p.wet;
    dry = 2.0f * p.dry * p.dry;
    swap = p.swap;

    // Recomputed every block, as upstream recomputes it on every parameter
    // change. The clamp is what keeps High inside the scratch arrays: 44
    // coefficients at 44.1 kHz against a bound of 49, and above roughly 48 kHz
    // the clamp is what caps it rather than the span.
    const float span = p.orderHigh ? kOrderSpanHigh : kOrderSpanNormal;
    O = (int) ((0.0001f + span * p.quality) * sr);
    if (O >= kOrdMax) O = kOrdMax - 1;
    if (O < 1) O = 1;
    if (profile == Profile::nuVo)
    {
        const float quality = std::isfinite (p.quality) ? std::clamp (p.quality, 0.0f, 1.0f) : 0.0f;
        const float spanAt48k = p.orderHigh ? 68.0f : 46.0f;
        O = std::clamp (6 + (int) (quality * spanAt48k * sr / 48000.0f), 6, kNuVoOrdMax - 1);

        const auto clampFinite = [] (float v, float lo, float hi, float fallback)
        {
            return std::isfinite (v) ? std::clamp (v, lo, hi) : fallback;
        };
        const float trimDb = clampFinite (p.nuVoFricativeDb, -48.0f, 0.0f, 0.0f);
        fricTrimTarget = trimDb == 0.0f ? 1.0f : dbToGain (trimDb);
    }

    {
        const auto clampFinite = [] (float v, float lo, float hi, float fallback)
        {
            return std::isfinite (v) ? std::clamp (v, lo, hi) : fallback;
        };
        const bool nv = profile == Profile::nuVo;
        tuningTarget.width      = clampFinite (nv ? p.nuVoWidth : p.tbWidth, 0.0f, 1.0f, 0.5f);
        tuningTarget.nasalDb    = clampFinite (nv ? p.nuVoNasalDb : p.tbNasalDb, -12.0f, 0.0f, 0.0f);
        tuningTarget.tiltDbOct  = clampFinite (nv ? p.nuVoTiltDbOct : p.tbTiltDbOct, -6.0f, 6.0f, 0.0f);
        tuningTarget.shiftSemis = clampFinite (nv ? p.nuVoShiftSemis : p.tbShiftSemis, -6.0f, 6.0f, 0.0f);
        tuningTarget.resonance  = clampFinite (nv ? p.nuVoResonance : p.tbResonance, 0.0f, 1.0f, 0.5f);
        tuningTarget.presenceDb = clampFinite (nv ? p.nuVoPresenceDb : p.tbPresenceDb, -12.0f, 12.0f, 0.0f);
        tuningTarget.response   = clampFinite (nv ? p.nuVoResponse : p.tbResponse, 0.0f, 1.0f, 1.0f);
        tuningTarget.smoothing  = clampFinite (nv ? p.nuVoSmoothing : p.tbSmoothing, 0.0f, 1.0f, 0.0f);
        art.setParams (nv ? p.nuVoArt : p.tbArt);
        tuningTarget.rhotic = art.params().rResonance;
        uv.setSensitivity (art.params().sensitivity);
    }

    const bool wantUnvoiced = p.unvoiced;
    if (wantUnvoiced != uv.running)
    {
        uv.reset();
        uv.running = wantUnvoiced;
    }
    unvoicedOn = wantUnvoiced;

    // Fricative Gain is only in effect while the passthrough is enabled; with
    // the feature off the passthrough term is not evaluated at all.
    passGain = kUvPassRef * dbToGain (p.fricativeGainDb);
    if (profile == Profile::nuVo)
        passGain *= 0.78f;

    lowEndOn = lowEnd.setAmount (p.lowEnd);
}

int TalkBoxCore::latencySamples() const noexcept
{
    return (unvoicedOn || fixedLookahead) ? uv.lookaheadSamples() : 0;
}

void TalkBoxCore::process (const float* inL, const float* inR,
                           float* outL, float* outR, int numSamples) noexcept
{
    if (profile == Profile::nuVo)
        processProfile<true> (inL, inR, outL, outR, numSamples);
    else
        processProfile<false> (inL, inR, outL, outR, numSamples);
}

template <bool fullRate>
void TalkBoxCore::processProfile (const float* inL, const float* inR,
                                 float* outL, float* outR, int numSamples) noexcept
{
    int p0 = pos;
    int p1 = (pos + N / 2) % N;
    float e = emphasis;
    float localFx = fx;
    const float h0 = 0.3f, h1 = 0.77f;
    // Alpha 0.6.1 Articulation: skipped entirely while neutral.
    const bool artT = art.temporalRunning();
    const bool artF = unvoicedOn && art.fricativeRunning();

    for (int i = 0; i < numSamples; ++i)
    {
        float modLive = swap ? inR[i] : inL[i];
        float carLive = swap ? inL[i] : inR[i];
        if constexpr (fullRate)
        {
            modLive = std::isfinite (modLive) ? std::clamp (modLive, -16.0f, 16.0f) : 0.0f;
            carLive = std::isfinite (carLive) ? std::clamp (carLive, -16.0f, 16.0f) : 0.0f;
        }

        // Both conditions gate the passthrough: an unvoiced sound in the
        // modulator, and a carrier actually sounding to be replaced. Both are
        // measured on the live signal, so the gate leads the delayed audio it
        // is applied to by the lookahead.
        if (artT)
            art.analyseLive (modLive);

        float gate = 0.0f;
        if (unvoicedOn)
            gate = uv.detect (modLive) * uv.carrierGate (carLive * carLive);

        float modDelayed, carDelayed;
        uv.delay (modLive, carLive, modDelayed, carDelayed);

        // Carrier and modulator are delayed together so the two stay aligned,
        // and the host is told about the latency so the output lands back on
        // the timeline. With the feature off nothing is delayed at all.
        // The host wrapper opts into fixed lookahead for both modes so toggling
        // Unvoiced cannot request a real-time DAW latency reconfiguration.
        // The library reference path retains its original zero-latency default.
        const float o = (unvoicedOn || fixedLookahead) ? modDelayed : modLive;
        float x = (unvoicedOn || fixedLookahead) ? carDelayed : carLive;
        const float dr = o;
        if (artT)
            art.analyseDelayed (o);

        float passSample = 0.0f;
        float duck = 1.0f;
        if (unvoicedOn)
        {
            const float band = uv.band (o);
            passSample = artF ? art.fricative (band * gate) * passGain : band * gate * passGain;
            if constexpr (fullRate)
            {
                fricTrim += fricTrimCoef * (fricTrimTarget - fricTrim);
                if (std::abs (fricTrimTarget - fricTrim) < 1.0e-6f) fricTrim = fricTrimTarget;
                passSample *= fricTrim;
            }
            duck = 1.0f - gate * (1.0f - kUvDuck);
        }

        if constexpr (! fullRate)
        {
            const float p = d0 + h0 * x;  d0 = d1;  d1 = x - h0 * p;
            const float q = d2 + h1 * d4; d2 = d3;  d3 = d4 - h1 * q;
            d4 = x;
            x = p + q;
        }

        if (fullRate || K++)
        {
            K = 0;

            car0[(size_t) p0] = car1[(size_t) p1] = x;  // carrier input

            if constexpr (fullRate)
            {
                const float analysed = analysisContour.process (o);
                x = analysed - preEmphasis * e;
                e = analysed;
            }
            else
            {
                x = o - e;  // original 6 dB/oct pre-emphasis
                e = o;
            }

            float w = window[(size_t) p0];
            localFx = buf0[(size_t) p0] * w;  buf0[(size_t) p0] = x * w;  // 50% overlapping hanning windows
            if (++p0 >= N) { lpc<fullRate> (buf0.data(), car0.data(), N, O);  p0 = 0; }

            w = 1.0f - w;
            localFx += buf1[(size_t) p1] * w;  buf1[(size_t) p1] = x * w;
            if (++p1 >= N) { lpc<fullRate> (buf1.data(), car1.data(), N, O);  p1 = 0; }
        }

        float lpcOut = localFx;
        if constexpr (! fullRate)
        {
            const float p = u0 + h0 * localFx; u0 = u1;  u1 = localFx - h0 * p;
            const float q = u2 + h1 * u4;      u2 = u3;  u3 = u4 - h1 * q;
            u4 = localFx;
            lpcOut = p + q;
        }

        // Restore the low end before the unvoiced mute, never after: a filter
        // downstream of the mute would ring on past it and leak vocoder tail
        // into the passage the mute is supposed to clear.
        if (lowEndOn)
            lpcOut = lowEnd.process (lpcOut);

        float snapSample = 0.0f;
        if (artT)
        {
            lpcOut = art.shapeVoiced (lpcOut);
            snapSample = art.snap (o);
        }

        float out;
        if (artT || artF)
        {
            // Articulation can exaggerate: the same soft ceiling NuVo uses
            // keeps bursts and noise inside headroom on both engines.
            float effect = lpcOut * duck + passSample + snapSample;
            if (! std::isfinite (effect)) effect = 0.0f;
            if (std::abs (effect) > 3.0f)
                effect = std::copysign (3.0f + std::tanh (std::abs (effect) - 3.0f), effect);
            out = wet * effect + dry * dr;
        }
        else if constexpr (fullRate)
        {
            float effect = lpcOut * duck + passSample;
            if (! std::isfinite (effect)) effect = 0.0f;
            if (std::abs (effect) > 3.0f)
                effect = std::copysign (3.0f + std::tanh (std::abs (effect) - 3.0f), effect);
            out = wet * effect + dry * dr;
        }
        else
        {
            out = wet * (lpcOut * duck + passSample) + dry * dr;
        }
        outL[i] = out;
        outR[i] = out;
    }

    emphasis = e;
    pos = p0;
    fx = localFx;

    const float den = 1.0e-10f;  // anti-denormal
    if (std::fabs (d0) < den) d0 = 0.0f;
    if (std::fabs (d1) < den) d1 = 0.0f;
    if (std::fabs (d2) < den) d2 = 0.0f;
    if (std::fabs (d3) < den) d3 = 0.0f;
    if (std::fabs (u0) < den) u0 = 0.0f;
    if (std::fabs (u1) < den) u1 = 0.0f;
    if (std::fabs (u2) < den) u2 = 0.0f;
    if (std::fabs (u3) < den) u3 = 0.0f;
}

//==============================================================================
template <bool fullRate>
void TalkBoxCore::lpc (float* buf, float* car, int n, int o) noexcept
{
    constexpr int maxOrder = fullRate ? kNuVoOrdMax : kOrdMax;
    float z[maxOrder], r[maxOrder], k[maxOrder];
    float G, x;
    int i, j, nn = n;

    for (j = 0; j <= o; j++, nn--)  // buf[] is already emphasized and windowed
    {
        z[j] = r[j] = 0.0f;
        for (i = 0; i < nn; i++) r[j] += buf[i] * buf[i + j];  // autocorrelation
    }
    advanceTuning();
    if constexpr (fullRate)
    {
        r[0] *= 1.0015f;
        for (int lag = 1; lag <= o; ++lag) r[lag] *= lagWindow[(size_t) lag];
    }
    else
    {
        r[0] *= 1.001f;  // stability fix
    }

    const float minimum = 0.00001f;
    if (r[0] < minimum) { for (i = 0; i < n; i++) buf[i] = 0.0f; return; }

    // LPC Response: below 100% the spectral shape (autocorrelation over r[0])
    // follows a running average across frames, so the model adapts more
    // slowly; level still follows every frame. A mix of positive definite
    // autocorrelations stays positive definite, so Durbin stays stable.
    if (tuning.response < 1.0f)
    {
        const float d = 1.0f - tuning.response;
        const float tau = 0.300f * d * d;   // up to 300 ms at 0%
        const float keep = std::exp (-hopSeconds / std::max (tau, 1.0e-4f));
        const float inv = 1.0f / r[0];
        for (j = 1; j <= o; j++)
        {
            const float now = r[j] * inv;
            if (! shapeAverageValid) shapeAverage[(size_t) j] = now;
            shapeAverage[(size_t) j] = keep * shapeAverage[(size_t) j] + (1.0f - keep) * now;
            r[j] = shapeAverage[(size_t) j] * r[0];
        }
        for (j = o + 1; j < (int) shapeAverage.size(); j++) shapeAverage[(size_t) j] = 0.0f;
        shapeAverageValid = true;
    }
    else
    {
        shapeAverageValid = false;
    }

    lpcDurbin<fullRate> (r, o, k, &G);  // calc reflection coeffs
    {
        if (G > 0.0f && (reshapeActive() || tuning.rhotic > 0.0f))
        {
            // Keep the 0.5.3 fit to measure against: tuning changes timbre,
            // not level. Both lattices are driven by this frame's own carrier
            // and the reshaped gain is matched to the original's output energy.
            float original[maxOrder];
            for (i = 1; i <= o; i++) original[i] = std::clamp (k[i], -0.995f, 0.995f);
            const float originalGain = G;
            const bool changed = reshapeEnvelope (r, o, k, &G);
            if (changed)
                for (i = 1; i <= o; i++) k[i] = std::clamp (k[i], -0.995f, 0.995f);
            const auto energy = [&] (const float* kk, float gain)
            {
                double sum = 0.0;
                for (j = 0; j <= o; j++) z[j] = 0.0f;
                for (i = 0; i < n; i++)
                {
                    x = gain * car[i];
                    for (j = o; j > 0; j--)
                    {
                        x -= kk[j] * z[j - 1];
                        z[j] = z[j - 1] + kk[j] * x;
                    }
                    z[0] = x;
                    sum += (double) x * x;
                }
                return sum;
            };
            if (changed)
            {
                const double before = energy (original, originalGain), after = energy (k, G);
                if (before > 0.0 && after > 0.0 && std::isfinite (after))
                    G *= (float) std::clamp (std::sqrt (before / after), 1.0 / 16.0, 16.0);
                for (j = 0; j <= o; j++) z[j] = 0.0f;
            }
        }
    }
    // Full-rate prediction and the one-sample difference have a quieter
    // residual. Match the voiced excitation before the unvoiced mix.
    if constexpr (fullRate) G *= 3.7f;

    // k[0] is never written by lpcDurbin and never read by the lattice below,
    // so the clamp starts at 1 rather than 0.
    for (i = 1; i <= o; i++)
    {
        if (k[i] > 0.995f) k[i] = 0.995f; else if (k[i] < -0.995f) k[i] = -0.995f;
    }

    // LPC Smoothing: glide from the previous frame's reflection coefficients
    // to this frame's over the first part of the frame. Every intermediate set
    // has |k| < 1, so the lattice stays stable throughout.
    const int glide = previousOrder > 0 && tuning.smoothing > 0.0f
                    ? std::min (n, (int) (tuning.smoothing * (float) n)) : 0;
    if (glide > 0)
    {
        float from[maxOrder], step[maxOrder];
        for (j = 1; j <= o; j++)
        {
            from[j] = j <= previousOrder ? previousK[(size_t) j] : 0.0f;
            step[j] = (k[j] - from[j]) / (float) glide;
        }
        const float gainStep = (G - previousGain) / (float) glide;
        float kk[maxOrder];
        for (i = 0; i < n; i++)
        {
            const float t = (float) std::min (i, glide);
            for (j = 1; j <= o; j++) kk[j] = from[j] + step[j] * t;
            x = (previousGain + gainStep * t) * car[i];
            for (j = o; j > 0; j--)
            {
                x -= kk[j] * z[j - 1];
                z[j] = z[j - 1] + kk[j] * x;
            }
            buf[i] = z[0] = x;
        }
    }
    else
    {
        for (i = 0; i < n; i++)
        {
            x = G * car[i];
            for (j = o; j > 0; j--)  // lattice filter
            {
                x -= k[j] * z[j - 1];
                z[j] = z[j - 1] + k[j] * x;
            }
            buf[i] = z[0] = x;  // output buf[] will be windowed elsewhere
        }
    }
    for (j = 1; j <= o; j++) previousK[(size_t) j] = k[j];
    previousGain = G;
    previousOrder = o;
}

template <bool fullRate>
void TalkBoxCore::lpcDurbin (const float* r, int p, float* k, float* g) noexcept
{
    int i, j;
    constexpr int maxOrder = fullRate ? kNuVoOrdMax : kOrdMax;
    float a[maxOrder], at[maxOrder], e = r[0];

    for (i = 0; i <= p; i++) a[i] = at[i] = 0.0f;

    for (i = 1; i <= p; i++)
    {
        k[i] = -r[i];

        for (j = 1; j < i; j++)
        {
            at[j] = a[j];
            k[i] -= a[j] * r[i - j];
        }
        if (std::fabs (e) < 1.0e-20f) { e = 0.0f;  break; }
        k[i] /= e;

        a[i] = k[i];
        for (j = 1; j < i; j++) a[j] = at[j] + k[i] * at[i - j];

        e *= 1.0f - k[i] * k[i];
    }

    if (e < 1.0e-20f) e = 0.0f;
    *g = std::sqrt (e);
}

} // namespace mdatb
