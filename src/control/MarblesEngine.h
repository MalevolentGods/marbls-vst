// SPDX-License-Identifier: AGPL-3.0-only
// Copyright 2026 Cobbles contributors.

#pragma once
#include "EngineState.h"
#include "FactoryScales.h"
#include <memory>
#include <algorithm>
#include <cstddef>

namespace marbls::control {
class MarblesEngine;
class RuntimeEngineState {
    friend class MarblesEngine;
    std::array<std::uint64_t,4096> fields_{};
    bool ready_{};
public:
    bool ready() const noexcept {return ready_;}
};
constexpr int engineBlock = 5;
constexpr double engineRate = 32000.0;
struct EngineParameters {
    int clock = 0, model = 0, range = 1, length = 8, tDeja = 0, xDeja = 0;
    float rate = 0, bias = .5f, jitter = 0, width = .5f, widthRandom = 0, deja = .5f;
    int xRange = 2, diversity = 0, scale = 0, xClock = 0;
    float spread = .5f, xBias = .5f, steps = .65f;
    bool external = false;
    int yRange = 2, yDivision = 4;
    float ySpread = .5f, yBias = .5f, ySteps = 0;
};
struct EngineInput {
    stmlib::GateFlags t[engineBlock]{}, x[engineBlock]{};
    double ppq[engineBlock]{};
    float sample = .5f;
};
struct EngineOutput {
    float volts[engineBlock][4]{};
    bool gates[engineBlock][3]{}, noteGates[engineBlock][3]{};
};
// Reproduce the firmware's zero-initialized storage before constructors run.
template <class T> class FirmwareObject {
  public:
    FirmwareObject() {
        reset();
    }
    ~FirmwareObject() {
        std::destroy_at(pointer);
    }
    FirmwareObject(const FirmwareObject &) = delete;
    FirmwareObject &operator=(const FirmwareObject &) = delete;
    void reset() {
        if (pointer)
            std::destroy_at(pointer);
        storage.fill(std::byte{});
        pointer = ::new (storage.data()) T;
    }
    T &get() {
        return *pointer;
    }

  private:
    alignas(T) std::array<std::byte, sizeof(T)> storage{};
    T *pointer = nullptr;
};
class MarblesEngine {
  public:
    MarblesEngine() {
        init(1);
    }
    void init(uint32_t seed);
    void process(const EngineParameters &, const EngineInput &, EngineOutput &);
    void loadScale(int slot, const marbles::Scale &);
    void save(EngineSnapshot &);
    // Non-processing validation transaction. Never use raw archive parsing from
    // a host processing entry; the coordinator stages complete target states.
    bool restore(const EngineSnapshot &);
    void captureRuntime(RuntimeEngineState&) noexcept;
    bool applyRuntime(const RuntimeEngineState&) noexcept;
    void invalidateHostPhase() {
        t.get().InvalidateHostPhase();
    }
    static bool validScale(const marbles::Scale &);

  private:
    bool restoreFields(EngineSnapshot &);
    FirmwareObject<marbles::RandomGenerator> random;
    FirmwareObject<marbles::RandomStream> stream;
    FirmwareObject<marbles::TGenerator> t;
    FirmwareObject<marbles::XYGenerator> xy;
    bool gateTail[3][2]{}, noteTail[3][2]{};
};
} // namespace marbls::control
