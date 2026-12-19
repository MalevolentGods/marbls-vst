// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Codecs.h"
#include <algorithm>
#include <cstring>
namespace marbls::sample::compressed {
using Buffer=std::array<unsigned char,2048>;
inline std::uint64_t be(const unsigned char* b,unsigned n){std::uint64_t x=0;while(n--)x=(x<<8)|*b++;return x;}
inline std::uint64_t le(const unsigned char* b,unsigned n){std::uint64_t x=0;for(unsigned i=0;i<n;++i)x|=std::uint64_t(b[i])<<(8*i);return x;}
inline bool read(const ByteSource& s,std::uint64_t at,void* b,std::size_t n){return s.read(at,{static_cast<std::byte*>(b),n});}
inline ProbeResult fail(ImportError e,const char* m){return {{e,m},{}};}
}
