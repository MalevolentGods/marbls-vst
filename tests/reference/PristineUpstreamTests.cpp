// SPDX-License-Identifier: AGPL-3.0-only
#include "ReferenceRun.h"
using namespace marbls::reference;
int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "baseline";
    const std::filesystem::path directory = argc > 2 ? argv[2] : "";
    return marbls::test::run("pristine upstream characterization", [&] {
        // Retain the inherited 42-scenario firmware parity baseline before
        // extending the exposed-setting matrix. No Host PPQ exists upstream.
        int baseline = 0;
        for (int clock : {1, 2}) for (int model = 0; model < 7; ++model)
            for (float deja : {0.f, .5f, 1.f}) {
                Parameters p;
                p.clock = clock; p.model = model; p.jitter = .3f;
                p.deja = deja; p.tDeja = p.xDeja = 1;
                Session original(production()), upstream(pristine());
                Trace trace(directory, "baseline-" + std::to_string(baseline));
                for (int tick = 0; tick < 64000; tick += 5) {
                    const auto in = inputAt(tick, 8000, 11000);
                    const auto expected = upstream.process(p, in);
                    equal(expected, original.process(p, in), baseline, tick);
                    finite(expected); trace.append(expected);
                }
                ++baseline;
            }
        std::cout << baseline << " baseline cases match bit-for-bit\n" << std::flush;
        if (mode == "baseline") return;
        int comparedCases = 0, differentCases = 0, hostCases = 0;
        for (int index = 0; const auto& p : cases) {
            if (p.clock == 0) { ++hostCases; ++index; continue; }
            Session original(production()), upstream(mode == "diagnostic" ? endpointDiagnostic() : pristine());
            Session repeat(mode == "diagnostic" ? endpointDiagnostic() : pristine());
            std::cout << "CASE " << index << '\n' << std::flush;
            Trace trace(directory, "pristine-" + std::to_string(index));
            std::uint64_t differences = 0;
            int first = -1;
            for (int tick = 0; tick < framesPerCase; tick += 5) {
                const auto in = inputAt(tick);
                const auto expected = upstream.process(p, in);
                equal(expected, repeat.process(p, in), index, tick);
                finite(expected); trace.append(expected);
                if (expected != original.process(p, in)) {
                    ++differences;
                    if (first < 0) first = tick;
                }
            }
            if (differences) {
                ++differentCases;
                std::cout << "DIFFERENCE case=" << index << " blocks=" << differences << " first_tick=" << first << '\n';
            }
            ++comparedCases; ++index;
        }
        if (mode == "diagnostic") REQUIRE(differentCases == 0);
        std::cout << baseline << " baseline cases match bit-for-bit; " << comparedCases
                  << " extended cases characterized; " << differentCases << " have differences; "
                  << hostCases << " Host PPQ cases are production-only\n";
    });
}
