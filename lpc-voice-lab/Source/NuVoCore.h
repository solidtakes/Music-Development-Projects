#pragma once

#include "TalkBoxCore.h"

namespace lpc
{
// Alternate profile of the same windowed LPC and adaptive lattice.
class NuVoCore final : public mdatb::TalkBoxCore
{
public:
    NuVoCore() noexcept : TalkBoxCore (Profile::nuVo)
    {
        useFixedLookahead (true);
    }
};
}
