#pragma once

#include "NuWahCore.h"
#include "VoiceEngine.h"

namespace lpc
{
// Alpha 0.6.0: selects between the LPC engines (TalkBox / NuVo, with their
// own crossfade inside VoiceEngine) and NuWah. While one side is active the
// other does not run, and the active side's output is passed through
// untouched, so TalkBox and NuVo stay bit-identical to Alpha 0.5.4. A switch
// across sides follows the same rule as VoiceEngine: the incoming side starts
// from cleared state, the outgoing side plays on at full level until the
// incoming one is ready, then a 10 ms linear crossfade.
class EngineSwitch
{
public:
    void prepare (double sr)
    {
        lpcEngine.prepare (sr);
        nuWah.prepare (sr);
        rampLength = std::max (1, (int) (0.010 * sr));
        reset();
    }

    void reset() noexcept
    {
        lpcEngine.reset();
        nuWah.reset();
        const int active = mode == VoiceMode::nuWah ? 1 : 0;
        running = { active == 0, active == 1 };
        primed = { INT_MAX, INT_MAX };
        position = active == 1 ? rampLength : 0;
    }

    void setMode (VoiceMode next) noexcept
    {
        const int target = next == VoiceMode::nuWah ? 1 : 0;
        if (target == 0) lpcEngine.setMode (next);
        if (next == mode) return;
        mode = next;
        if (! running[(size_t) target])
        {
            if (target == 0) lpcEngine.reset(); else nuWah.reset();
            running[(size_t) target] = true;
            primed[(size_t) target] = 0;
        }
    }

    void setParams (const mdatb::TalkBoxCore::Params& p, const NuWahParams& w)
    {
        if (running[0]) lpcEngine.setParams (p);
        nuWah.setParams (w);
    }

    int latencySamples() const noexcept { return lpcEngine.latencySamples(); }
    VoiceMode currentMode() const noexcept { return mode; }
    const NuWahCore& nuWahCore() const noexcept { return nuWah; }

    void process (const float* voice, const float* carrier, float* left, float* right, int count) noexcept
    {
        if (! (running[0] && running[1]))
        {
            if (running[0]) lpcEngine.process (voice, carrier, left, right, count);
            else            nuWah.process (voice, left, right, count);
            advance ((size_t) (running[0] ? 0 : 1), count);
            return;
        }

        const int target = mode == VoiceMode::nuWah ? 1 : 0;
        const int readyAt = target == 1 ? nuWah.readySamples() : lpcEngine.readySamples (mode);
        for (int done = 0; done < count;)
        {
            const int n = std::min (kSubBlock, count - done);
            lpcEngine.process (voice + done, carrier + done, aL.data(), aR.data(), n);
            nuWah.process (voice + done, bL.data(), bR.data(), n);
            for (int i = 0; i < n; ++i)
            {
                if (primed[(size_t) target] >= readyAt)
                {
                    if (target == 1 && position < rampLength) ++position;
                    else if (target == 0 && position > 0) --position;
                }
                advance (0, 1);
                advance (1, 1);
                const float g = (float) position / (float) rampLength;
                left[done + i] = right[done + i] = (1.0f - g) * aL[(size_t) i] + g * bL[(size_t) i];
            }
            done += n;
        }
        if (target == 0 && position == 0)          running[1] = false;
        if (target == 1 && position == rampLength) running[0] = false;
    }

private:
    static constexpr int kSubBlock = 256;
    void advance (size_t index, int n) noexcept
    {
        primed[index] = primed[index] > INT_MAX - n ? INT_MAX : primed[index] + n;
    }

    VoiceEngine lpcEngine;
    NuWahCore nuWah;
    VoiceMode mode = VoiceMode::talkBox;
    std::array<bool, 2> running { true, false };
    std::array<int, 2> primed { INT_MAX, INT_MAX };
    int rampLength = 441, position = 0;
    std::array<float, kSubBlock> aL {}, aR {}, bL {}, bR {};
};
}
