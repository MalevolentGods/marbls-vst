// SPDX-License-Identifier: AGPL-3.0-only
#include "PatternActions.h"
namespace marbls::state {
std::optional<PatternSeed> nextPatternSeed(PatternSeed before) noexcept{
    if(!before.seed || before.ordinal==UINT64_MAX)return std::nullopt;
    const auto sequence=before.sequence*UINT64_C(6364136223846793005)+UINT64_C(1442695040888963407);
    auto seed=std::uint32_t(sequence>>32)^std::uint32_t(sequence);if(!seed)seed=1;
    if(seed==before.seed)seed=seed==UINT32_MAX?1:seed+1;
    return PatternSeed{sequence,before.ordinal+1,seed};
}
}
