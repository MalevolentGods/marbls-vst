// SPDX-License-Identifier: AGPL-3.0-only
#include "TestHarness.h"
#include <atomic>
#include <string_view>
#include <thread>
int main(int argc, char** argv) {
    return marbls::test::run("assertion and concurrency harness", [&] {
        if (argc == 2 && std::string_view(argv[1]) == "--negative-control") REQUIRE(false);
        bool caught = false;
        try { REQUIRE(2 + 2 == 5); } catch (const std::runtime_error&) { caught = true; }
        REQUIRE(caught); // Assertions remain enabled in Release/NDEBUG.
        std::atomic<int> value{};
        std::thread worker([&] { value.store(42, std::memory_order_release); });
        worker.join();
        REQUIRE(value.load(std::memory_order_acquire) == 42);
    });
}
