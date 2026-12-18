// SPDX-License-Identifier: AGPL-3.0-only
#include "ReferenceRun.h"
using namespace marbls::reference;
int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "characterize";
    const std::filesystem::path directory = argc > 2 ? argv[2] : "";
    return marbls::test::run(mode, [&] {
        std::uint64_t compared = 0, activeFrames = 0;
        for (int index = 0; const auto& p : cases) {
            Session oracle(production()), subject(mode == "candidate" ? candidate() : production());
            Session noise(production(), seed + 1);
            Trace trace(directory, "production-" + std::to_string(index));
            for (int tick = 0; tick < framesPerCase; tick += 5) {
                const auto in = inputAt(tick);
                const auto expected = oracle.process(p, in);
                noise.process(p, inputAt(tick + 10)); // Other instances cannot alter the private RNG.
                auto actual = subject.process(p, in);
                if (mode == "negative-control" && index == 0 && tick == 10)
                    actual.volts[0][0] ^= 1; // One independently injected bit must be detected.
                equal(expected, actual, index, tick);
                finite(expected);
                trace.append(expected);
                for (auto& frame : expected.gates) activeFrames += frame[0] || frame[1] || frame[2];
                ++compared;
            }
            ++index;
        }
        REQUIRE(activeFrames > 0);
        std::cout << std::size(cases) << " cases; " << compared << " native blocks; "
                  << activeFrames << " frames with raw t gates; exact X/Y/gate/note bits\n";
    });
}
