// SPDX-License-Identifier: AGPL-3.0-only
#include "state/StateCodec.h"
#include <fstream>
#include <iostream>
#include <vector>
int main(int argc,char** argv){
    using namespace marbls::state;
    if(argc!=2)return 2;
    std::ifstream input(argv[1],std::ios::binary|std::ios::ate);const auto size=input.tellg();
    if(size<=0 || size>std::streamoff(maxPayloadBytes+stateHeaderBytes))return 2;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));input.seekg(0);input.read(reinterpret_cast<char*>(bytes.data()),size);if(!input)return 2;
    PatchState patch;const auto error=decodeState(bytes,patch);if(error!=StateError::None)return 1;
    const auto& media=patch.media;
    std::cout<<"{\"decode_error\":0,\"has_sample\":"<<(patch.hasSample?"true":"false")
        <<",\"storage\":"<<int(media.storage)<<",\"frames\":"<<media.playable.frames<<",\"rate\":"<<media.playable.rate
        <<",\"channels\":"<<int(media.playable.layout)<<",\"region_start\":"<<patch.region.start<<",\"region_end\":"<<patch.region.end
        <<",\"source_channels\":"<<patch.provenance.originalChannels<<",\"selected_channels\":["<<patch.provenance.selectedChannels[0]<<','<<patch.provenance.selectedChannels[1]
        <<"],\"payload_bytes\":"<<media.payloadBytes<<",\"payload_offset\":"<<media.payloadOffset<<",\"reference_kind\":"<<int(media.kind)<<"}\n";
}
