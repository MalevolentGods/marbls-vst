// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <string>

namespace marbls::platform {
// Read on the import worker, regardless of whether the editor is open.
std::string configuredLibraryRoot();
#ifdef _WIN32
std::string configuredProjectRoot();
#endif
}
