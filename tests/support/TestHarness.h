// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace marbls::test {
inline void require(bool condition, std::string_view expression, const char* file, int line) {
    if (!condition)
        throw std::runtime_error(std::string(file) + ':' + std::to_string(line) +
                                 ": assertion failed: " + std::string(expression));
}
template<class Function> int run(std::string_view name, Function test) {
    try {
        test();
        std::cout << "PASS " << name << '\n';
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL " << name << ": " << e.what() << '\n';
        return 1;
    } catch (...) {
        std::cerr << "FAIL " << name << ": unknown exception\n";
        return 1;
    }
}
} // namespace marbls::test
#define REQUIRE(...) ::marbls::test::require(bool((__VA_ARGS__)), #__VA_ARGS__, __FILE__, __LINE__)
