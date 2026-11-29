#include "VoiceEngine.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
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
        for (int h = 1; h <= 180; ++h)
            cycle[i] += (float) (0.25 / h * std::sin (2.0 * pi * h * i / cycle.size()));
    Samples result (length);
    for (size_t i = 0; i < length; ++i) result[i] = cycle[i % cycle.size()];
    return result;
}

Samples render (int rate, const Samples& voice, const Samples& carrier, Mode mode,
                bool high, bool unvoiced = false, double* cpu = nullptr)
{
    lpc::VoiceEngine engine;
    engine.setMode (mode);
    engine.prepare (rate);
    mdatb::TalkBoxCore::Params params;
    params.wet = 0.75f;
    params.orderHigh = high;
    params.unvoiced = unvoiced;
    params.fricativeGainDb = -7.1f;
    engine.setParams (params);
    Samples out (voice.size());
    std::array<float, block> right {};
    const auto start = std::chrono::steady_clock::now();
    for (size_t i = 0; i < out.size(); i += block)
        engine.process (voice.data() + i, carrier.data() + i, out.data() + i, right.data(),
                        (int) std::min ((size_t) block, out.size() - i));
    if (cpu != nullptr)
        *cpu = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count()
             * rate / out.size();
    return out;
}

double bandRms (const Samples& signal, int rate, double centre, double radius = 150.0)
{
    const int count = rate / 5;
    const int start = (int) signal.size() - count;
    double power = 0;
    for (double f = 100.0 * std::floor ((centre - radius) / 100.0);
         f <= centre + radius; f += 100.0)
    {
        if (f < centre - radius) continue;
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

double peakWindow (const Samples& x, int rate, int start, int stop)
{
    const int window = rate / 100;
    double peak = 0.0;
    for (int i = start; i + window <= stop; i += std::max (1, window / 4))
        peak = std::max (peak, rms (x, i, i + window));
    return peak;
}

double upperMidContrast (int rate, bool high, const Samples& carrier, Mode mode)
{
    const auto makeTone = [rate] (double frequency)
    {
        Samples voice ((size_t) rate / 2);
        for (size_t i = 0; i < voice.size(); ++i)
            voice[i] = (float) (0.1 * std::sin (2.0 * pi * frequency * i / rate));
        return voice;
    };
    constexpr double fA = 2600.0, fB = 4800.0, fC = 6800.0;
    const auto a = render (rate, makeTone (fA), carrier, mode, high);
    const auto b = render (rate, makeTone (fB), carrier, mode, high);
    const auto c = render (rate, makeTone (fC), carrier, mode, high);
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
    for (auto mode : { Mode::talkBox, Mode::nuVo })
    {
        const auto* name = mode == Mode::talkBox ? "TalkBox" : "NuVo-LPC";
        const auto audio = render (rate, voice, carrier, mode, true, true);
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

    bool passed = true;
    for (int rate : { 44100, 48000, 96000 })
    {
        const auto carrier = saw (rate, (size_t) rate / 2);
        lpc::VoiceEngine timing;
        timing.prepare (rate);
        const int lookahead = timing.latencySamples();
        for (bool high : { false, true })
        {
            std::array<Samples, 4> original, nuvo;
            double msTalkBox = 0.0, msNuVo = 0.0;
            double low = 0.0, upper = 0.0, top = 0.0;
            for (size_t i = 0; i < vowels.size(); ++i)
            {
                const auto voice = makeVowel (rate, vowels[i]);
                double cpuA = 0.0, cpuB = 0.0;
                original[i] = render (rate, voice, carrier, Mode::talkBox, high, false, &cpuA);
                nuvo[i] = render (rate, voice, carrier, Mode::nuVo, high, false, &cpuB);
                msTalkBox += cpuA / vowels.size();
                msNuVo += cpuB / vowels.size();

                const auto level = [rate] (const Samples& x) { return rms (x, rate * 3 / 10, rate / 2); };
                const auto matchedBandChange = [&] (double centre, double radius)
                {
                    return dbRatio (bandRms (nuvo[i], rate, centre, radius) / level (nuvo[i]),
                                    bandRms (original[i], rate, centre, radius) / level (original[i]));
                };
                low += matchedBandChange (1200, 400) / vowels.size();
                upper += matchedBandChange (5000, 3000) / vowels.size();
                top += matchedBandChange (12000, 4000) / vowels.size();
            }
            const auto a = vowelMetrics (rate, original);
            const auto b = vowelMetrics (rate, nuvo);
            const double upperA = upperMidContrast (rate, high, carrier, Mode::talkBox);
            const double upperB = upperMidContrast (rate, high, carrier, Mode::nuVo);
            std::printf ("%d Hz %s: F2 discrimination TalkBox %.2f / NuVo %.2f dB, weakest %.2f / %.2f dB\n",
                         rate, high ? "High" : "Normal", a.contrast, b.contrast, a.weakest, b.weakest);
            std::printf ("  vowel RMS match %+.2f dB; matched 0.8-1.6k %+.2f, 2-8k %+.2f, "
                         "8-16k %+.2f dB; upper-mid tracking %.2f / %.2f dB\n",
                         dbRatio (a.level, b.level), low, upper, top, upperA, upperB);
            std::printf ("  CPU %.2f / %.2f ms per second of audio (TalkBox / NuVo)\n", msTalkBox, msNuVo);
            passed = passed && b.level > 1.0e-4 && b.contrast >= a.contrast - 1.5 && b.weakest > 0.0
                   && upperB >= upperA - 3.5 && upper > -1.5 && (rate == 96000 || top > 0.5);

            for (int type = 0; type < 3; ++type)
            {
                const auto voice = burst (rate, type);
                const auto outA = render (rate, voice, carrier, Mode::talkBox, high, true);
                const auto outB = render (rate, voice, carrier, Mode::nuVo, high, true);
                const int start = rate / 5 + lookahead;
                const int end = start + rate / 8;
                const double change = dbRatio (peakWindow (outB, rate, start, end) / b.level,
                                               peakWindow (outA, rate, start, end) / a.level);
                std::printf ("  %s proxy, vowel-RMS matched peak %+.2f dB vs TalkBox\n",
                             type == 0 ? "B" : type == 1 ? "P" : "S", change);
                passed = passed && (type == 2 ? change < 0.6 : change > -2.0);
            }
        }
    }
    std::puts (passed ? "All NuVo LPC tests passed." : "NUVO LPC TEST FAILED.");
    return passed ? 0 : 1;
}
