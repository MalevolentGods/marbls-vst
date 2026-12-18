// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "sample/Codecs.h"
namespace marbls::state {
struct IdentityResult { sample::ImportStatus status;SampleIdentity identity; };
struct FileDigestResult { sample::ImportStatus status;Digest digest;std::uint64_t bytes{}; };
struct ProvenanceResult { sample::ImportStatus status;SourceProvenance provenance; };
sample::ImportStatus sanitizePcm(sample::DecodedAudio&,const sample::ByteSource* cancellation=nullptr) noexcept;
IdentityResult identifyAudio(sample::DecodedAudio&,const sample::ByteSource* cancellation=nullptr) noexcept;
FileDigestResult hashFile(const sample::ByteSource&) noexcept;
ProvenanceResult describeSource(const sample::CodecInfo&,const sample::DecodedAudio&,
                               const FileDigestResult&,std::string_view osBuild) noexcept;
}
