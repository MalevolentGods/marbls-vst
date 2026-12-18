// SPDX-License-Identifier: AGPL-3.0-only
#include "ImportFixture.h"
int main() {
    int failures=0;unsigned tested=0,resource=0;
    for(const auto& f:marbls::test::importFixtures) {
        auto family=std::string_view(f.family);
        if(family!="WAV" && family!="AIFF")continue;
        if(f.resource){++resource;continue;} // Resource/timing acceptance is T023/T036.
        failures+=marbls::test::runImportFixture(f);++tested;
    }
    failures+=marbls::test::run("PCM manifest coverage",[&]{REQUIRE(tested==229+MARBLS_LOCAL_MUSIC && resource==4);});
    return failures?1:0;
}
