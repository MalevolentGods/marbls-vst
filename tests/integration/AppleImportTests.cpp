// SPDX-License-Identifier: AGPL-3.0-only
#include "ImportFixture.h"
int main() {
    int failures=0;unsigned tested=0,resource=0;
    for(const auto& f:marbls::test::importFixtures) {
        auto family=std::string_view(f.family);
        if(family!="M4A" && family!="MP3" && family!="AAC")continue;
        if(f.resource){++resource;continue;} // 2 GiB size/throughput cases are T023/T036.
        failures+=marbls::test::runCompressedFixture(f);++tested;
    }
    failures+=marbls::test::run("Apple codec manifest coverage",[&]{REQUIRE(tested==102 && resource==4);});
    return failures?1:0;
}
