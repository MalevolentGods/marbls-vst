// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>
#include <memory>
namespace marbls::plugin {
class PluginSession;
std::shared_ptr<void> awaitLiveProject(std::weak_ptr<PluginSession>,std::uint64_t) noexcept;
}
