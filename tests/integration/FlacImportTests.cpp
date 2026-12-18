// SPDX-License-Identifier: AGPL-3.0-only
#include "ImportFixture.h"
int main() {
    int failures=0;unsigned tested=0;
    for(const auto& f:marbls::test::importFixtures) {
        if(std::string_view(f.family)!="FLAC")continue;
        failures+=marbls::test::runImportFixture(f);++tested;
    }
    failures+=marbls::test::run("FLAC manifest coverage",[&]{REQUIRE(tested==150);});
    return failures?1:0;
}
