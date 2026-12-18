// SPDX-License-Identifier: AGPL-3.0-only
#include "ImportFixture.h"
int main() {
    int failures=0;unsigned tested=0;
    for(const auto& f:marbls::test::importFixtures) {
        if(std::string_view(f.family)!="OGG")continue;
        failures+=marbls::test::runCompressedFixture(f);++tested;
    }
    failures+=marbls::test::run("Vorbis and excluded Ogg manifest coverage",[&]{REQUIRE(tested==19);});
    return failures?1:0;
}
