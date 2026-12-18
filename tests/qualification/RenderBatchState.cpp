// SPDX-License-Identifier: AGPL-3.0-only
// External qualification helper. Never linked into the plugin.
#include "state/StateCodec.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <vector>

using namespace marbls;
std::unique_ptr<state::PatchState> readState(const char* name) {
    std::ifstream file(name, std::ios::binary | std::ios::ate);
    const auto size = file.tellg();
    if (size <= 0 || size > std::streamoff(state::maxPayloadBytes + state::stateHeaderBytes))
        throw std::runtime_error("invalid state size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0); file.read(reinterpret_cast<char*>(bytes.data()), size);
    auto patch = std::make_unique<state::PatchState>();
    if (!file || state::decodeState(bytes, *patch) != state::StateError::None)
        throw std::runtime_error("state decode failed");
    return patch;
}
std::string hex(const state::Digest& digest) {
    std::ostringstream out;
    for (auto byte : digest) out << std::hex << std::setfill('0') << std::setw(2) << unsigned(byte);
    return out.str();
}
void inspect(const state::PatchState& p) {
    std::cout << std::setprecision(17) << "{\"frames\":" << p.sample.frames
        << ",\"rate\":" << p.sample.rate << ",\"channels\":" << unsigned(p.sample.layout)
        << ",\"storage\":" << unsigned(p.media.storage)
        << ",\"audio_sha256\":\"" << hex(p.sample.audio) << "\",\"source_sha256\":\""
        << hex(p.provenance.originalFile) << "\",\"reference_sha256\":\"" << hex(p.media.referencedFile)
        << "\",\"reference\":" << std::quoted(std::string(p.media.location.view()))
        << ",\"reference_kind\":" << unsigned(p.media.kind) << ",\"reference_bytes\":" << p.media.referencedBytes
        << ",\"payload_offset\":" << p.media.payloadOffset << ",\"payload_bytes\":" << p.media.payloadBytes
        << ",\"region\":[" << p.region.start << ',' << p.region.end << "],\"slices\":[";
    for (unsigned i=0; i<=p.slices.count; ++i) std::cout << (i?",":"") << p.slices.boundaries[i];
    std::cout << "],\"capture\":" << (p.captured.present?"true":"false")
        << ",\"pending\":" << p.pendingIntentCount << ",\"pending_reset\":" << p.pendingResetRevision
        << ",\"controls\":{";
    unsigned index=0;
    for (const auto& parameter : plugin::parameters()) {
        std::cout << (index?",":"") << '"' << parameter.id << "\":" << p.controls.values[index]; ++index;
    }
    std::cout << "}}\n";
}
int main(int argc, char** argv) {
    try {
        if (argc==3 && std::string_view(argv[1])=="inspect") { inspect(*readState(argv[2])); return 0; }
        // prepare TEMPLATE_STATE PORTABLE_MANIFEST ABS_PAYLOAD_PATH FILE_SHA256 OUTPUT_STATE
        if (argc!=7 || std::string_view(argv[1])!="prepare") return 2;
        auto p=readState(argv[2]), imported=readState(argv[3]);
        if (!imported->hasSample || imported->media.kind!=state::ReferenceKind::PortablePayload ||
            !std::filesystem::path(argv[4]).is_absolute() || std::string_view(argv[5]).size()!=64 ||
            std::filesystem::exists(argv[6])) throw std::runtime_error("invalid preparation inputs/destination");
        p->hasSample=true; p->sample=imported->sample; p->provenance=imported->provenance; p->media=imported->media;
        if (!p->media.location.set(argv[4])) throw std::runtime_error("reference too long");
        p->media.rootHint={}; p->media.referencedBytes=std::filesystem::file_size(argv[4]);
        for (unsigned i=0;i<32;++i) {
            const auto pair=std::string(argv[5]+2*i,2);
            if (pair.find_first_not_of("0123456789abcdef")!=std::string::npos) throw std::runtime_error("invalid hash");
            p->media.referencedFile[i]=static_cast<std::uint8_t>(std::stoul(pair,nullptr,16));
        }
        p->region={0,p->sample.frames};
        if (!state::equalSlices(p->sample,p->region,1,p->slices)) throw std::runtime_error("slice preparation failed");
        p->captured={}; p->pendingIntentCount=0; p->pendingIntents={}; p->pendingResetRevision=0; p->replay={};
        p->acceptedRevision=p->completedRevision; p->supersededRevision=0;
        auto set=[&](plugin::ParamId id,double value) {
            if (!plugin::setParameter(p->controls,id,value)) throw std::runtime_error("invalid parameter");
        };
        set(0x200,1); set(0x201,0); set(0x202,-12); set(0x203,5); set(0x204,5); set(0x205,0);
        for (unsigned lane=0;lane<3;++lane) {
            const auto base=0x300+lane*0x20;
            set(base,lane==1?1:0); set(base+1,0); set(base+2,0); set(base+3,0);
            set(base+4,0); set(base+5,0); set(base+6,0); set(base+7,1);
            set(base+8,0); set(base+9,0); set(base+10,0); set(base+11,1);
        }
        unsigned parameterIndex=0;
        for (const auto& parameter : plugin::parameters()) {
            p->working.bridge.automationEndpoints[parameterIndex]=
                *plugin::toNormalized(parameter.id,p->controls.values[parameterIndex]);
            ++parameterIndex;
        }
        std::vector<std::uint8_t> bytes(state::maxPayloadBytes+state::stateHeaderBytes);
        const auto result=state::encodeState(*p,bytes);
        if (result.error!=state::StateError::None) throw std::runtime_error("encode failed");
        std::ofstream output(argv[6],std::ios::binary);
        output.write(reinterpret_cast<const char*>(bytes.data()),result.size); output.close();
        if (!output) throw std::runtime_error("write failed");
        inspect(*readState(argv[6]));
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
