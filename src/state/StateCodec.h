// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PatchState.h"
#include <span>
namespace marbls::state {
inline constexpr std::uint32_t stateSchema=3;
inline constexpr std::size_t maxPayloadBytes=1024*1024, stateHeaderBytes=20;
inline constexpr std::size_t pendingIntentWireBytes=26;
enum class StateError { None, TooLarge, Truncated, Magic, UnsupportedVersion, Checksum, InvalidValue, InvalidText, InvalidEngine, TrailingBytes };
struct EncodedState { StateError error=StateError::InvalidValue; std::size_t size=0; };
EncodedState encodeState(const PatchState&,std::span<std::uint8_t>) noexcept;
StateError decodeState(std::span<const std::uint8_t>,PatchState&) noexcept;
std::uint32_t stateChecksum(std::span<const std::uint8_t>) noexcept;
bool validUtf8(std::string_view) noexcept;
}
