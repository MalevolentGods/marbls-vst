// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <cstdint>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#include <stdexcept>
#endif

namespace marbls::platform {
// Used only during setup or by file workers.
inline void randomBytes(void* bytes, unsigned size) {
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, static_cast<PUCHAR>(bytes), size, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0)
        throw std::runtime_error("Could not generate random bytes");
#else
    ::arc4random_buf(bytes, size);
#endif
}
inline std::uint32_t randomSeed() {
    std::uint32_t seed;
    randomBytes(&seed, sizeof seed);
    return seed ? seed : 1;
}
}
