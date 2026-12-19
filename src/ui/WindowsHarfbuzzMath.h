// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <cmath>

// HarfBuzz needs a constexpr NaN. Older UCRT headers compute infinity * 0,
// which clang-cl rejects during constant evaluation.
#undef NAN
#define NAN (__builtin_nanf(""))
