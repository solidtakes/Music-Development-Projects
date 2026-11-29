#include "VoiceEngine.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <tuple>
#include <vector>

namespace
{
constexpr double pi = 3.141592653589793;
constexpr int block = 251;
using Samples = std::vector<float>;
using Mode = lpc::VoiceMode;

struct Vowel { double f1, f2, f3; };
constexpr std::array<Vowel, 4> vowels {{
    { 320, 2420, 3180 }, { 355, 840, 2350 }, { 740, 1320, 2890 }, { 420, 1740, 1920 }
}};

double rms (const Samples& samples, int start, int end)
{
    double power = 0.0;
    for (int i = start; i < end; ++i) power += (double) samples[(size_t) i] * samples[(size_t) i];
    return std::sqrt (power / (end - start));
}

double dbRatio (double a, double b) { return 20.0 * std::log10 ((a + 1.0e-12) / (b + 1.0e-12)); }

Samples makeVowel (int rate, Vowel vowel)
{
    constexpr int harmonics = 48;
    std::array<double, harmonics> gains {};
    for (int h = 1; h <= harmonics; ++h)
    {
        const double f = 125.0 * h;
        const auto formant = [f] (double centre, double width)
        {
            const auto distance = (f - centre) / width;
            return std::exp (-0.5 * distance * distance);
        };
        gains[(size_t) h - 1] = (0.055 + formant (vowel.f1, 110)
                                       + 0.92 * formant (vowel.f2, 155)
                                       + 0.60 * formant (vowel.f3, 195)) / std::sqrt ((double) h);
    }
    // Repeat one 40 ms waveform. All harmonics are exact DFT bins in this period
    // at each test rate, even when the fundamental period is fractional.
    Samples wave ((size_t) rate / 25);
    for (size_t i = 0; i < wave.size(); ++i)
        for (int h = 1; h <= harmonics; ++h)
            wave[i] += (float) (gains[(size_t) h - 1] * std::sin (2.0 * pi * 125.0 * h * i / rate));
    const double scale = 0.10 / rms (wave, 0, (int) wave.size());
    Samples voice ((size_t) rate / 2);
    for (size_t i = 0; i < voice.size(); ++i)
        voice[i] = (float) (scale * wave[i % wave.size()]);
    return voice;
}

Samples saw (int rate, size_t length)
{
    Samples cycle ((size_t) rate / 100);
    for (size_t i = 0; i < cycle.size(); ++i)
        for (int h = 1; h <= 116; ++h)
            cycle[i] += (float) (0.25 / h * std::sin (2.0 * pi * h * i / cycle.size()));
    Samples result (length);
    for (size_t i = 0; i < length; ++i) result[i] = cycle[i % cycle.size()];
    return result;
}

Samples render (int rate, const Samples& voice, const Samples& carrier, Mode mode,
                float tracking, bool high, bool unvoiced = false, int* latency = nullptr)
{
    lpc::VoiceEngine engine;
    engine.setMode (mode);
    engine.setNuVoTracking (tracking);
    engine.prepare (rate);
    mdatb::TalkBoxCore::Params params;
    params.wet = 0.75f;
    params.orderHigh = high;
    params.unvoiced = unvoiced;
    params.fricativeGainDb = -7.1f;
    engine.setParams (params);
    if (latency != nullptr) *latency = engine.latencySamples();
    Samples out (voice.size());
    std::array<float, block> right {};
    for (size_t i = 0; i < out.size(); i += block)
        engine.process (voice.data() + i, carrier.data() + i, out.data() + i, right.data(),
                        (int) std::min ((size_t) block, out.size() - i));
    return out;
}

double bandRms (const Samples& signal, int rate, double centre)
{
    const int count = rate / 5;
    const int start = (int) signal.size() - count;
    double power = 0;
    for (double f = 100.0 * std::floor ((centre - 150.0) / 100.0);
         f <= centre + 150.0; f += 100.0)
    {
        if (f < centre - 150.0) continue;
        const double q = 2.0 * std::cos (2.0 * pi * f / rate);
        double last = 0, previous = 0;
        for (int i = start; i < start + count; ++i)
        {
            const double next = signal[(size_t) i] + q * last - previous;
            previous = last;
            last = next;
        }
        power += last * last + previous * previous - q * last * previous;
    }
    return std::sqrt (power) / count;
}

struct VowelMetrics
{
    double contrast = 0.0, level = 0.0, weakest = 0.0;
};

VowelMetrics vowelMetrics (int rate, const std::array<Samples, 4>& signals)
{
    VowelMetrics metric;
    metric.weakest = 100.0;
    for (size_t i = 0; i < vowels.size(); ++i)
    {
        const double own = bandRms (signals[i], rate, vowels[i].f2);
        metric.level += rms (signals[i], rate * 3 / 10, rate / 2) / vowels.size();
        for (size_t j = i + 1; j < vowels.size(); ++j)
        {
            // Pairwise F2 preference cancels fixed output EQ and global gain.
            const double contrast = (dbRatio (own, bandRms (signals[i], rate, vowels[j].f2))
                                   + dbRatio (bandRms (signals[j], rate, vowels[j].f2),
                                              bandRms (signals[j], rate, vowels[i].f2))) * 0.5;
            metric.contrast += contrast / 6.0;
            metric.weakest = std::min (metric.weakest, contrast);
        }
    }
    return metric;
}

Samples burst (int rate, int type)
{
    Samples voice ((size_t) rate / 2, 0.0f);
    const int start = rate / 5;
    const int duration = (type == 2 ? 85 : 10) * rate / 1000;
    for (int i = 0; i < duration; ++i)
    {
        const double t = (double) i / rate;
        const double shape = std::sin (pi * i / duration);
        const double a = type == 0 ? 410 : type == 1 ? 850 : 5350;
        const double b = type == 0 ? 950 : type == 1 ? 1680 : 6850;
        const double c = type == 0 ? 1330 : type == 1 ? 2480 : 8200;
        voice[(size_t) (start + i)] = (float) (0.13 * shape * (std::sin (2 * pi * a * t)
                                     + std::sin (2 * pi * b * t) + std::sin (2 * pi * c * t)));
    }
    return voice;
}

bool same (const Samples& a, const Samples& b)
{
    return a.size() == b.size() && std::memcmp (a.data(), b.data(), a.size() * sizeof (float)) == 0;
}

bool trackingAutomationReturnsToZero()
{
    constexpr int rate = 48000;
    const auto voice = makeVowel (rate, vowels[0]);
    const auto carrier = saw (rate, voice.size());
    lpc::NuVoCore legacy, variable;
    legacy.prepare (rate);
    variable.prepare (rate);
    Samples baseline (voice.size()), automated (voice.size()), right (voice.size());
    legacy.process (voice.data(), carrier.data(), baseline.data(), right.data(), (int) voice.size());
    constexpr int start = rate / 10, off = rate / 3, ramp = rate / 50;
    const auto process = [&] (int begin, int end, float tracking)
    {
        variable.setTracking (tracking);
        variable.process (voice.data() + begin, carrier.data() + begin,
                          automated.data() + begin, right.data(), end - begin);
    };
    process (0, start, 0.0f);
    process (start, off, 0.75f);
    process (off, (int) voice.size(), 0.0f);
    const bool matches = std::equal (baseline.begin(), baseline.begin() + start, automated.begin())
                      && std::equal (baseline.begin() + off + ramp, baseline.end(), automated.begin() + off + ramp);
    const bool differs = ! std::equal (baseline.begin() + start + ramp, baseline.begin() + off,
                                       automated.begin() + start + ramp);
    return matches && differs
        && std::all_of (automated.begin(), automated.end(), [] (float x) { return std::isfinite (x) && std::abs (x) < 1; });
}

double peakWindow (const Samples& x, int rate, int start, int stop)
{
    const int window = rate / 100;
    double peak = 0.0;
    for (int i = start; i + window <= stop; i += std::max (1, window / 4))
        peak = std::max (peak, rms (x, i, i + window));
    return peak;
}

double upperMidContrast (int rate, bool high, const Samples& carrier, float tracking)
{
    const auto makeTone = [rate] (double frequency)
    {
        Samples voice ((size_t) rate / 2);
        for (size_t i = 0; i < voice.size(); ++i)
            voice[i] = (float) (0.1 * std::sin (2.0 * pi * frequency * i / rate));
        return voice;
    };
    constexpr double fA = 2600.0, fB = 4800.0, fC = 6800.0;
    const auto a = render (rate, makeTone (fA), carrier, Mode::nuVo, tracking, high);
    const auto b = render (rate, makeTone (fB), carrier, Mode::nuVo, tracking, high);
    const auto c = render (rate, makeTone (fC), carrier, Mode::nuVo, tracking, high);
    return (dbRatio (bandRms (a, rate, fA), bandRms (a, rate, fB))
          + dbRatio (bandRms (b, rate, fB), bandRms (b, rate, fA))
          + dbRatio (bandRms (b, rate, fB), bandRms (b, rate, fC))
          + dbRatio (bandRms (c, rate, fC), bandRms (c, rate, fB))) * 0.25;
}

// Listening renders share one voice and one carrier. The caller can apply
// measured loudness offsets in exported files without affecting the tests.
int exportSpeech (const std::string& input, const std::string& prefix)
{
    constexpr int rate = 48000;
    std::ifstream stream (input, std::ios::binary | std::ios::ate);
    const auto size = (std::streamoff) stream.tellg();
    if (size <= 0 || size % sizeof (float) != 0)
        return 1;
    Samples voice ((size_t) size / sizeof (float));
    stream.seekg (0);
    if (! stream.read (reinterpret_cast<char*> (voice.data()), size))
        return 1;
    const auto carrier = saw (rate, voice.size());
    for (const auto& [name, mode, tracking] : {
        std::tuple<const char*, Mode, float> { "TalkBox", Mode::talkBox, 0.0f },
        { "NuVo-0", Mode::nuVo, 0.0f }, { "NuVo-100", Mode::nuVo, 1.0f } })
    {
        const auto audio = render (rate, voice, carrier, mode, tracking, true, true);
        std::ofstream out (prefix + name + ".f32", std::ios::binary);
        if (! out.write (reinterpret_cast<const char*> (audio.data()),
                         (std::streamsize) (sizeof (float) * audio.size())))
            return 1;
    }
    return 0;
}
}

int main (int argc, char** argv)
{
    if (argc == 4 && std::strcmp (argv[1], "--render-speech") == 0)
        return exportSpeech (argv[2], argv[3]);

    bool passed = trackingAutomationReturnsToZero();
    std::puts (passed ? "Tracking automation returns to exact legacy output." : "Tracking automation failed.");
    for (int rate : { 44100, 48000, 96000 })
    {
        const auto carrier = saw (rate, (size_t) rate / 2);
        for (bool high : { false, true })
        {
            std::array<Samples, 4> legacy, tracked, talkbox, negative;
            int latency = 0, trackedLatency = 0;
            for (size_t i = 0; i < vowels.size(); ++i)
            {
                const auto voice = makeVowel (rate, vowels[i]);
                legacy[i] = render (rate, voice, carrier, Mode::nuVo, 0, high, false, &latency);
                tracked[i] = render (rate, voice, carrier, Mode::nuVo, 1, high, false, &trackedLatency);
                talkbox[i] = render (rate, voice, carrier, Mode::talkBox, 0, high);
                passed = passed && same (talkbox[i], render (rate, voice, carrier, Mode::talkBox, 1, high));
                negative[i] = legacy[i];
                for (auto& x : negative[i]) x *= 4.0f;
            }
            const auto before = vowelMetrics (rate, legacy);
            const auto after = vowelMetrics (rate, tracked);
            const auto flagship = vowelMetrics (rate, talkbox);
            const auto gainOnly = vowelMetrics (rate, negative);
            std::printf ("%d Hz %d bands: pairwise vowel contrast %.2f -> %.2f dB, TalkBox %.2f; "
                         "weakest %.2f -> %.2f dB, Tracking RMS match %+.2f dB\n",
                         rate, high ? 32 : 16, before.contrast, after.contrast, flagship.contrast,
                         before.weakest, after.weakest, dbRatio (before.level, after.level));
            passed = passed && latency == trackedLatency && latency > 0
                   && std::abs (gainOnly.contrast - before.contrast) < 0.01
                   && after.contrast > before.contrast + 1.0;
            const double midBefore = upperMidContrast (rate, high, carrier, 0);
            const double midAfter = upperMidContrast (rate, high, carrier, 1);
            std::printf ("  2.6 / 4.8 / 6.8 kHz transfer contrast %.2f -> %.2f dB\n", midBefore, midAfter);
            passed = passed && midAfter > midBefore + (high ? 0.75 : 0.10);

            for (int type = 0; type < 3; ++type)
            {
                const auto voice = burst (rate, type);
                const auto a = render (rate, voice, carrier, Mode::nuVo, 0, high, true);
                const auto b = render (rate, voice, carrier, Mode::nuVo, 1, high, true);
                const auto tb = render (rate, voice, carrier, Mode::talkBox, 0, high, true);
                const int start = rate / 5 + latency;
                const int stop = start + rate * (type == 2 ? 100 : 14) / 1000;
                const double change = dbRatio (rms (b, start, stop) / after.level,
                                               rms (a, start, stop) / before.level);
                const int peakEnd = start + rate / 8;
                const double compared = dbRatio (peakWindow (b, rate, start, peakEnd) / after.level,
                                                 peakWindow (tb, rate, start, peakEnd) / flagship.level);
                std::printf ("  %s, vowel-RMS matched: early change vs legacy %+.2f dB, peak vs TalkBox %+.2f dB\n",
                             type == 0 ? "B proxy" : type == 1 ? "P proxy" : "S proxy", change, compared);
                passed = passed && (type == 2 ? change < -0.25 : change > 0.5);
            }
            const auto silent = Samples (carrier.size(), 0.0f);
            const auto a = render (rate, silent, carrier, Mode::nuVo, 1, high, true);
            const auto b = render (rate, makeVowel (rate, vowels[0]), silent, Mode::nuVo, 1, high, true);
            passed = passed && same (a, silent) && same (b, silent);
        }
    }
    std::puts (passed ? "All NuVo tracking tests passed." : "NUVO TRACKING TEST FAILED.");
    return passed ? 0 : 1;
}
