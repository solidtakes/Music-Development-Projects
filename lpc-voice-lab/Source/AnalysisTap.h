#pragma once

// Alpha 0.7.0 visual engine: audio -> editor sample transfer.
//
// Ported from the RMX Lab VIS-05 AnalysisTap (single producer, single
// consumer, wait-free, no allocation). Each frame carries the three signals
// the visualiser shows: voice (modulator, after Mic In gain), carrier (after
// Carrier gain) and the final output. The audio thread only copies floats
// into a ring while an editor is showing; it never draws or blocks, and the
// audio it returns is untouched.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace lpcvis
{
class AnalysisTap
{
public:
    using Frame = std::array<float, 3>;   // voice, carrier, output
    enum Channel { voice = 0, carrier = 1, output = 2 };
    struct WriteRange { uint32_t start = 0; int count = 0; };
    static_assert (std::atomic<uint32_t>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);

    // Set by the editor's visualiser while it is on screen.
    std::atomic<bool> active { false };
    // Written in prepareToPlay; read by the editor.
    std::atomic<double> sampleRate { 48000.0 };

    WriteRange beginWrite (int count) const noexcept
    {
        if (! active.load (std::memory_order_relaxed)) return {};
        const auto head = written.load (std::memory_order_relaxed);
        const auto used = head - consumed.load (std::memory_order_acquire);
        return { head, std::min (count, static_cast<int> (capacity - used)) };
    }
    void write (uint32_t index, const Frame& frame) noexcept { samples[index & mask] = frame; }
    void finishWrite (WriteRange range) noexcept
    {
        if (range.count > 0) written.store (range.start + (uint32_t) range.count, std::memory_order_release);
    }

    template <class Consumer> void drain (Consumer&& consume) noexcept
    {
        const auto head = written.load (std::memory_order_acquire);
        auto tail = consumed.load (std::memory_order_relaxed);
        while (tail != head)
            consume (samples[tail++ & mask]);
        consumed.store (head, std::memory_order_release);
    }
    void discard() noexcept
    {
        consumed.store (written.load (std::memory_order_acquire), std::memory_order_release);
    }

private:
    static constexpr uint32_t capacity = 16384, mask = capacity - 1;
    // Heap storage (192 KB): processors are often created on the stack.
    std::vector<Frame> samples = std::vector<Frame> (capacity);
    std::atomic<uint32_t> written { 0 }, consumed { 0 };
};
} // namespace lpcvis
