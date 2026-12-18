// SPDX-License-Identifier: AGPL-3.0-only
// Read-only external qualification helper. Never linked into the plug-in.
#include "state/StateCodec.h"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace marbls;
static std::unique_ptr<state::PatchState> read(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size <= 0 || size > std::streamoff(state::maxPayloadBytes + state::stateHeaderBytes))
        throw std::runtime_error("invalid state size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0); file.read(reinterpret_cast<char*>(bytes.data()), size);
    auto p = std::make_unique<state::PatchState>();
    if (!file || state::decodeState(bytes, *p) != state::StateError::None)
        throw std::runtime_error("state decode failed");
    return p;
}
int main(int argc, char** argv) {
    try {
        if (argc != 3 && argc != 4) return 2;
        const std::string_view command(argv[1]);
        if ((argc == 3 && command != "inspect") || (argc == 4 && command != "compare")) return 2;
        auto a = read(argv[2]);
        std::cout << std::boolalpha << std::setprecision(17);
        if (argc == 3) {
            const auto transpose = *plugin::parameterIndex(0x325);
            std::cout << "{\"root_hint\":" << std::quoted(std::string(a->media.rootHint.view()))
                << ",\"has_sample\":" << a->hasSample
                << ",\"capture_present\":" << a->captured.present
                << ",\"capture_transpose\":" << a->captured.controls.values[transpose]
                << ",\"controls_equal_capture\":" << (a->controls == a->captured.controls)
                << ",\"capture_sample_equal\":" << (a->sample == a->captured.sample)
                << ",\"capture_region_equal\":" << (a->region == a->captured.region)
                << ",\"capture_slices_equal\":" << (a->slices == a->captured.slices)
                << ",\"bridge_host_sample\":" << a->working.bridge.hostSample << "}\n";
            return 0;
        }
        auto b = read(argv[3]);
        // Engine archive v1 writes the RandomGenerator state in its first
        // eight-byte slot (MarblesEngine::save and EngineAccess::visit).
        const auto& first = a->working.engine;
        const auto& second = b->working.engine;
        const bool sameRandom = first.version == 1 && second.version == 1 &&
            first.size >= 8 && second.size >= 8 &&
            std::equal(first.bytes.begin(), first.bytes.begin() + 8, second.bytes.begin());
        std::cout << "{\"schema_equal\":" << (a->schema == b->schema && a->algorithm == b->algorithm && a->factoryScales == b->factoryScales)
            << ",\"sample_equal\":" << (a->hasSample == b->hasSample && a->sample == b->sample)
            << ",\"provenance_equal\":" << (a->provenance == b->provenance)
            << ",\"region_equal\":" << (a->region == b->region)
            << ",\"slices_equal\":" << (a->slices == b->slices)
            << ",\"controls_equal\":" << (a->controls == b->controls)
            << ",\"capture_equal\":" << (a->captured == b->captured)
            << ",\"working_equal\":" << (a->working == b->working)
            << ",\"working_rng_equal\":" << sameRandom
            << ",\"working_engine_equal\":" << (a->working.engine == b->working.engine)
            << ",\"working_bridge_equal\":" << (a->working.bridge == b->working.bridge)
            << ",\"working_beat_equal\":" << (a->working.beat == b->working.beat)
            << ",\"initial_restart_equal\":" << (a->working.initialRestart == b->working.initialRestart)
            << ",\"initial_beat_equal\":" << (a->working.initialBeat == b->working.initialBeat)
            << ",\"seed_action_equal\":" << (a->working.seedSequence == b->working.seedSequence && a->working.actionOrdinal == b->working.actionOrdinal && a->working.latestSeed == b->working.latestSeed)
            << ",\"reset_controls_equal\":" << (a->captured.present && a->captured.controls == b->controls)
            << ",\"reset_region_equal\":" << (a->captured.region == b->region)
            << ",\"reset_slices_equal\":" << (a->captured.slices == b->slices)
            << ",\"reset_seed_action_equal\":" << (a->captured.seedSequence == b->working.seedSequence && a->captured.actionOrdinal == b->working.actionOrdinal && a->captured.latestSeed == b->working.latestSeed)
            << ",\"reset_engine_equal\":" << (a->captured.restart == b->working.engine)
            << "}\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
