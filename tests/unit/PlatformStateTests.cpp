// SPDX-License-Identifier: AGPL-3.0-only
#include "StateFixture.h"

using namespace marbls;
int main() {
    int result=0;
    result |= test::run("Windows references round-trip on either host", [] {
        auto patch=test::savedPatch();
        for(auto path:{"D:/Sessions/音楽/kick.wav",R"(C:\Tracks\Bass.wav)"}) {
            patch.media.location={};
            REQUIRE(patch.media.location.set(path));
            state::PatchState restored;
            REQUIRE(state::decodeState(test::encoded(patch),restored)==state::StateError::None);
            REQUIRE(restored==patch);
        }
        patch.media.kind=state::ReferenceKind::ProjectRelative;
        patch.media.location={};
        REQUIRE(patch.media.rootHint.set("E:/Live Projects/Loops Project"));
        REQUIRE(patch.media.location.set("Samples/MARBLS/loop.wav"));
        state::PatchState restored;
        REQUIRE(state::decodeState(test::encoded(patch),restored)==state::StateError::None);
        REQUIRE(restored==patch);
    });
    result |= test::run("foreign drive and separator tricks cannot escape the media directory", [] {
        auto patch=test::savedPatch();
        std::vector<std::uint8_t> out(state::maxPayloadBytes+20);
        for(auto path:{"C:relative.wav","9:/bad.wav","C:/a/../b","D:/file:stream","//server/volume"}) {
            REQUIRE(patch.media.location.set(path));
            REQUIRE(state::encodeState(patch,out).error==state::StateError::InvalidValue);
        }
        patch.media.kind=state::ReferenceKind::ProjectRelative;
        for(auto path:{"Samples/MARBLS/..\\escape.wav","Samples/MARBLS/a:alternate","C:/M.wav"}) {
            REQUIRE(patch.media.location.set(path));
            REQUIRE(state::encodeState(patch,out).error==state::StateError::InvalidValue);
        }
    });
    return result;
}
