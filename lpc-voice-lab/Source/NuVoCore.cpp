#include "NuVoCore.h"

namespace lpc
{
namespace
{
float bounded (float x, float lo, float hi) noexcept
{
    return std::isfinite (x) ? std::clamp (x, lo, hi) : lo;
}
float input (float x) noexcept { return std::isfinite (x) ? std::clamp (x, -16.0f, 16.0f) : 0.0f; }
}

void NuVoCore::Bandpass::configure (double f, double q, double rate) noexcept
{
    const double w = 6.283185307179586 * f / rate;
    const double alpha = std::sin (w) / (2.0 * q);
    b0 = alpha / (1.0 + alpha);
    b2 = -b0;
    a1 = -2.0 * std::cos (w) / (1.0 + alpha);
    a2 = (1.0 - alpha) / (1.0 + alpha);
    reset();
}

double NuVoCore::Bandpass::process (double x) noexcept
{
    const double y = b0 * x + z1;
    z1 = -a1 * y + z2;
    z2 = b2 * x - a2 * y;
    if (std::abs (z1) < 1.0e-20) z1 = 0;
    if (std::abs (z2) < 1.0e-20) z2 = 0;
    return y;
}

void NuVoCore::prepare (double sampleRate)
{
    // Run at the real rate, exactly like TalkBoxCore's added stages, so the
    // lookahead (and therefore the reported latency) matches it at every rate,
    // and the band filters are tuned for the rate they actually run at.
    sr = std::isfinite (sampleRate) && sampleRate > 0 ? sampleRate : 44100;
    const auto configure = [this] (auto& bank)
    {
        const double top = std::clamp (sr * 0.4, 240.0, 8000.0);
        const double ratio = std::pow (top / 120.0, 1.0 / (bank.size() - 1));
        const double q = std::clamp (1.0 / (ratio - 1.0), 1.0, 12.0);
        double frequency = 120.0;
        for (auto& band : bank)
        {
            band.voice.configure (frequency, q, sr);
            band.carrier.configure (frequency, q, sr);
            frequency *= ratio;
        }
    };
    configure (normal);
    configure (high);
    const auto configureTracking = [this] (auto& bank)
    {
        const double top = std::clamp (sr * 0.4, 240.0, 11000.0);
        const double ratio = std::pow (top / 120.0, 1.0 / (bank.size() - 1));
        const double baseQ = std::clamp (1.0 / (ratio - 1.0), 1.0, 12.0);
        double frequency = 120.0;
        for (auto& band : bank)
        {
            const double w = 6.283185307179586 * frequency / sr;
            // Broaden each section before cascading to maintain coverage
            // between log-spaced bands, including near the top of the bank.
            const double q = 0.70 * baseQ * std::sin (w) / w;
            band.voice.configure (frequency, q, sr);
            band.voiceSkirt.configure (frequency, q, sr);
            band.carrier.configure (frequency, q, sr);
            const double f2 = frequency * frequency;
            const double presence = f2 / (f2 + 1500.0 * 1500.0)
                                  * (5000.0 * 5000.0) / (f2 + 5000.0 * 5000.0);
            // A mild bandwidth correction, voiced presence emphasis, and a
            // high-band taper. Unlike a differentiator, noise above 6 kHz
            // does not keep gaining weight.
            const double compensation = std::clamp (std::pow (1000.0 / frequency, 0.10), 0.82, 1.15);
            const double hiss = f2 / (6500.0 * 6500.0);
            band.weight = compensation * (0.78 + 2.5 * presence)
                        * (1.0 - 0.60 * (hiss * hiss) / (1 + hiss * hiss));
            band.presence = 1.0 / (1.0 + f2 / (3200.0 * 3200.0));
            frequency *= ratio;
        }
    };
    configureTracking (trackingNormal);
    configureTracking (trackingHigh);
    trackingLength = std::max (1, (int) (0.020 * sr));
    trackingQuality = -1.0f;
    uv.prepare ((float) sr);
    lowEnd.prepare ((float) sr);
    reset();
    setParams (params);
}

void NuVoCore::reset() noexcept
{
    for (auto& band : normal) band.reset();
    for (auto& band : high) band.reset();
    for (auto& band : trackingNormal) band.reset();
    for (auto& band : trackingHigh) band.reset();
    trackingMix = trackingTarget;
    trackingRemaining = 0;
    uv.resetAll();
    lowEnd.reset();
}

void NuVoCore::TrackingBand::reset() noexcept
{
    voice.reset();
    voiceSkirt.reset();
    carrier.reset();
    envelope = carrierSample = 0.0;
}

void NuVoCore::setTracking (float amount) noexcept
{
    amount = bounded (amount, 0, 1);
    if (amount == trackingTarget)
        return;
    if (trackingMix == 0 && trackingTarget == 0)
    {
        for (auto& band : trackingNormal) band.reset();
        for (auto& band : trackingHigh) band.reset();
    }
    trackingTarget = amount;
    trackingRemaining = trackingLength;
    trackingStep = (trackingTarget - trackingMix) / (float) trackingLength;
}

void NuVoCore::setParams (const Params& p) noexcept
{
    if (p.orderHigh != params.orderHigh)
    {
        for (auto& band : normal) band.reset();
        for (auto& band : high) band.reset();
        for (auto& band : trackingNormal) band.reset();
        for (auto& band : trackingHigh) band.reset();
    }
    if (p.unvoiced != params.unvoiced) uv.reset();
    params = p;
    params.quality = bounded (p.quality, 0, 1);
    params.fricativeGainDb = bounded (p.fricativeGainDb, -24, 12);
    wet = 0.5f * std::pow (bounded (p.wet, 0, 1), 2.0f);
    dry = 2.0f * std::pow (bounded (p.dry, 0, 1), 2.0f);
    fricativeGain = mdatb::kUvPassRef * std::pow (10.0f, params.fricativeGainDb * 0.05f);
    // Higher Quality follows consonant envelopes faster; Order selects 16/32 bands.
    attack = 1.0 - std::exp (-1.0 / (sr * (0.008 - 0.006 * params.quality)));
    release = 1.0 - std::exp (-1.0 / (sr * (0.060 - 0.040 * params.quality)));
    if (trackingQuality != params.quality)
    {
        trackingQuality = params.quality;
        const auto setTiming = [this] (auto& bank)
        {
            for (auto& band : bank)
            {
                // Speed up voiced formants and low/mid plosive energy.
                // High bands have a slower attack and no extra burst feed.
                const double speed = 1.0 - band.presence;
                const double up = 0.0003 + 0.0010 * (1.0 - trackingQuality) + 0.0018 * speed;
                const double down = 0.009 + 0.010 * (1.0 - trackingQuality) + 0.007 * band.presence;
                band.attack = 1.0 - std::exp (-1.0 / (sr * up));
                band.release = 1.0 - std::exp (-1.0 / (sr * down));
            }
        };
        setTiming (trackingNormal);
        setTiming (trackingHigh);
    }
    lowEndOn = lowEnd.setAmount (bounded (p.lowEnd, 0, 1));
}

template <size_t N>
float NuVoCore::track (std::array<TrackingBand, N>& bank, float voice, float carrier) noexcept
{
    for (auto& band : bank)
    {
        const double magnitude = std::abs (band.voiceSkirt.process (band.voice.process (voice))) * band.weight;
        band.envelope += (magnitude > band.envelope ? band.attack : band.release)
                       * (magnitude - band.envelope);
        if (band.envelope < 1.0e-20) band.envelope = 0;
        // One synthesis section keeps adjacent carrier bands summing smoothly.
        band.carrierSample = band.carrier.process (carrier);
    }

    double sum = 0;
    for (size_t i = 0; i < N; ++i)
    {
        const double envelope = bank[i].envelope;
        const double neighbour = (bank[i == 0 ? 1 : i - 1].envelope
                                + bank[i == N - 1 ? N - 2 : i + 1].envelope) * 0.5;
        const double contrast = std::max (0.28 * envelope, envelope - 0.37 * neighbour);
        sum += bank[i].carrierSample * contrast;
    }
    return (float) (sum * 8.0);
}

void NuVoCore::process (const float* voice, const float* carrier,
                        float* left, float* right, int count) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        const float liveVoice = input (params.swap ? carrier[i] : voice[i]);
        const float liveCarrier = input (params.swap ? voice[i] : carrier[i]);
        float gate = 0;
        if (params.unvoiced)
            gate = uv.detect (liveVoice) * uv.carrierGate (liveCarrier * liveCarrier);
        float v, c;
        uv.delay (liveVoice, liveCarrier, v, c); // same fixed 25 ms host latency
        const auto synthesize = [this, v, c] (auto& bank)
        {
            double sum = 0;
            for (auto& band : bank)
            {
                const double magnitude = std::abs (band.voice.process (v));
                band.envelope += (magnitude > band.envelope ? attack : release)
                               * (magnitude - band.envelope);
                if (band.envelope < 1.0e-20) band.envelope = 0;
                sum += band.carrier.process (c) * band.envelope;
            }
            return (float) (sum * 8.0);
        };
        float effect = params.orderHigh ? synthesize (high) : synthesize (normal);
        if (trackingRemaining > 0)
            trackingMix = --trackingRemaining == 0 ? trackingTarget : trackingMix + trackingStep;
        if (trackingMix > 0)
        {
            const float shaped = params.orderHigh ? track (trackingHigh, v, c) : track (trackingNormal, v, c);
            effect = trackingMix < 1 ? effect + trackingMix * (shaped - effect) : shaped;
        }
        if (lowEndOn) effect = lowEnd.process (effect);
        if (params.unvoiced)
        {
            const float pass = trackingMix > 0 ? fricativeGain * (1.0f - 0.35f * trackingMix) : fricativeGain;
            effect = effect * (1.0f - gate * (1.0f - mdatb::kUvDuck))
                   + uv.band (v) * gate * pass;
        }
        // Bound the new wet path only. Dry keeps the original 2*dry^2 taper.
        effect = std::isfinite (effect) ? 4.0f * std::tanh (effect * 0.25f) : 0.0f;
        left[i] = right[i] = wet * effect + dry * v;
    }
}
}
