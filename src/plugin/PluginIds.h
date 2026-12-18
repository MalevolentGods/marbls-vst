// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstdint>
#include <string_view>
namespace marbls::plugin {
// SDK FUID constructor words in contract order (not a native-endian byte dump).
inline constexpr std::array<std::uint32_t, 4> processorUid{0xDEC67F85,0xC62E4A2A,0xAE8A10AF,0x3EF67D81};
inline constexpr std::array<std::uint32_t, 4> controllerUid{0x46F71739,0x09AB4C10,0x93D7474E,0xE29DB2BE};
inline constexpr std::string_view product = "MARBLS";
inline constexpr std::string_view bundle = "com.malevolentgods.marbls";
inline constexpr std::string_view manufacturerCode = "Mlvg", compatibilityCode = "Mmuc";
}
