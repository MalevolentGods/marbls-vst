// SPDX-License-Identifier: AGPL-3.0-only
// Copyright 2026 Cobbles contributors.

#pragma once
#include "marbles/random/x_y_generator.h"
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>

namespace marbls::control {
// Explicit field archive. Never persists object layout, padding, or pointers.
struct EngineSnapshot {
    std::array<uint8_t, 32768> bytes{};
    uint32_t size = 0;
};
struct EngineAccess {
    template <class A> static void visit(A &a, marbles::RandomGenerator &v) {
        a(v.state_);
    }
    template <class A> static void visit(A &a, stmlib::HysteresisQuantizer &v) {
        a(v.quantized_value_);
        a.check(v.quantized_value_ >= 0 && v.quantized_value_ <= 128);
    }
    template <class A> static void visit(A &a, stmlib::HysteresisQuantizer2 &v) {
        a(v.num_steps_, v.hysteresis_, v.scale_, v.offset_, v.quantized_value_);
        a.check(v.num_steps_ > 0 && v.num_steps_ <= 128 && v.quantized_value_ >= 0 &&
                v.quantized_value_ < v.num_steps_);
    }
    template <class A> static void visit(A &a, marbles::RandomSequence &v) {
        a(v.loop_, v.history_, v.loop_write_head_, v.length_, v.step_, v.record_head_,
          v.replay_head_, v.replay_start_, v.replay_hash_, v.replay_shift_, v.deja_vu_);
        int r = v.redo_read_ptr_ ? int(v.redo_read_ptr_ - v.loop_) : -1;
        int w = v.redo_write_ptr_ ? int(v.redo_write_ptr_ - v.loop_) : -1;
        int h = v.redo_write_history_ptr_ ? int(v.redo_write_history_ptr_ - v.history_) : -1;
        a(r, w, h);
        a.check(r >= 0 && r < 16 && w >= -1 && w < 16 && h >= -1 && h < 16);
        if constexpr (A::reading) {
            if (a.ok) {
                v.redo_read_ptr_ = v.loop_ + r;
                v.redo_write_ptr_ = w < 0 ? nullptr : v.loop_ + w;
                v.redo_write_history_ptr_ = h < 0 ? nullptr : v.history_ + h;
            }
        }
        a.check(v.length_ >= 1 && v.length_ <= 16 && v.step_ >= 0 && v.step_ < 16 &&
                v.loop_write_head_ >= 0 && v.loop_write_head_ < 16);
        a.check(v.record_head_ >= 0 && v.record_head_ < 16 && v.replay_head_ >= -1 &&
                v.replay_head_ < 16 && v.replay_start_ >= 0 && v.replay_start_ < 16 &&
                v.replay_shift_ <= 2);
        for (auto x : v.loop_)
            a.check(x >= 0 && x <= 2);
        for (auto x : v.history_)
            a.check(x >= 0 && x <= 1);
    }
    template <class A> static void visit(A &a, marbles::RampGenerator &v) {
        a(v.phase_);
    }
    template <class A> static void visit(A &a, marbles::RampDivider &v) {
        a(v.phase_, v.train_phase_, v.max_train_phase_, v.f_ratio_, v.reset_counter_,
          v.reset_at_next_pulse_);
    }
    template <class A> static void visit(A &a, marbles::SlaveRamp &v) {
        a(v.phase_, v.max_phase_, v.ratio_, v.pulse_width_, v.target_, v.pulse_length_,
          v.bernoulli_, v.must_complete_);
    }
    template <class A> static void visit(A &a, marbles::RampExtractor &v) {
        a(v.current_pulse_);
        for (auto &p : v.history_)
            a(p.on_duration, p.total_duration, p.bucket, p.pulse_width);
        a(v.next_bucket_, v.prediction_hash_table_, v.predicted_period_, v.prediction_accuracy_,
          v.average_pulse_width_, v.train_phase_, v.frequency_, v.max_output_phase_,
          v.max_train_phase_, v.reset_frequency_, v.target_frequency_, v.lp_coefficient_,
          v.f_ratio_, v.next_f_ratio_, v.next_max_train_phase_, v.reset_counter_, v.reset_interval_,
          v.audio_rate_, v.num_consistent_audio_rate_pulses_, v.max_frequency_,
          v.audio_rate_period_, v.audio_rate_period_hysteresis_, v.reset_at_next_pulse_);
        a.check(v.current_pulse_ < 16 && v.max_frequency_ > 0 && v.max_frequency_ <= 1);
        for (auto p : v.history_)
            a.check(p.total_duration > 0);
    }
    template <class A> static void visit(A &a, marbles::LagProcessor &v) {
        a(v.ramp_start_, v.ramp_value_, v.lp_state_, v.previous_phase_);
    }
    template <class A> static void visit(A &a, marbles::Quantizer &v) {
        a(v.voltage_);
        for (auto &l : v.level_) {
            a(l.bitmask, l.first, l.last);
            a.check(l.first < 16 && l.last < 16 && l.bitmask != 0);
        }
        a(v.feedback_, v.base_interval_, v.base_interval_reciprocal_, v.num_degrees_,
          v.level_quantizer_);
        a.check(v.num_degrees_ > 0 && v.num_degrees_ <= 16 && v.base_interval_ > 0 &&
                v.base_interval_ <= 10);
    }
    template <class A> static void visit(A &a, marbles::OutputChannel &v) {
        a(v.spread_, v.bias_, v.steps_, v.scale_index_, v.register_mode_, v.register_value_,
          v.register_transposition_, v.previous_steps_, v.previous_phase_, v.reacquisition_counter_,
          v.previous_voltage_, v.voltage_, v.quantized_voltage_, v.scale_offset_.scale,
          v.scale_offset_.offset, v.lag_processor_, v.quantizer_);
        a.check(v.scale_index_ >= 0 && v.scale_index_ < 6 && v.reacquisition_counter_ <= 20);
    }
    template <class A> static void visit(A &a, marbles::TGenerator &v) {
        a(v.host_phase_valid_, v.host_ratio_, v.one_hertz_, v.model_, v.range_, v.rate_, v.bias_,
          v.jitter_, v.pulse_width_mean_, v.pulse_width_std_, v.master_phase_, v.jitter_multiplier_,
          v.phase_difference_, v.previous_external_ramp_value_, v.use_external_clock_,
          v.divider_pattern_length_, v.streak_counter_, v.markov_history_, v.markov_history_ptr_,
          v.drum_pattern_step_, v.drum_pattern_index_, v.sequence_, v.ramp_extractor_,
          v.ramp_generator_, v.slave_ramp_, v.bias_quantizer_, v.rate_quantizer_);
        a.check(v.model_ >= 0 && v.model_ <= 6 && v.range_ >= 0 && v.range_ <= 2 &&
                v.markov_history_ptr_ >= 0 && v.markov_history_ptr_ < 16 &&
                v.drum_pattern_index_ < 18 && v.drum_pattern_step_ <= 8);
    }
    template <class A> static void visit(A &a, marbles::XYGenerator &v) {
        a(v.random_sequence_, v.output_channel_, v.ramp_extractor_, v.ramp_divider_,
          v.external_clock_stabilization_counter_, v.use_shifted_sequences_);
        a.check(v.external_clock_stabilization_counter_ >= 0 &&
                v.external_clock_stabilization_counter_ <= 16);
    }
};

template <bool Read> struct StateArchive {
    static constexpr bool reading = Read;
    std::span<uint8_t> data;
    size_t position = 0;
    bool ok = true;
    void check(bool v) {
        ok &= v;
    }
    template <class... T> void operator()(T &...v) {
        (field(v), ...);
    }
    template <class T> void field(T &value) {
        if constexpr (std::is_array_v<T>) {
            for (auto &item : value)
                field(item);
        } else if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>) {
            // Fixed-width, little-endian slots; floats retain every bit.
            uint64_t bits = 0;
            if constexpr (!Read) {
                if constexpr (std::is_same_v<T, float>)
                    bits = std::bit_cast<uint32_t>(value);
                else if constexpr (std::is_same_v<T, double>)
                    bits = std::bit_cast<uint64_t>(value);
                else
                    bits = static_cast<uint64_t>(value);
            }
            if (position + 8 > data.size()) {
                ok = false;
                return;
            }
            for (unsigned i = 0; i < 8; ++i) {
                if constexpr (Read)
                    bits |= uint64_t(data[position++]) << (8 * i);
                else
                    data[position++] = uint8_t(bits >> (8 * i));
            }
            if constexpr (Read) {
                if constexpr (std::is_same_v<T, float>) {
                    check((bits >> 32) == 0);
                    value = std::bit_cast<float>(uint32_t(bits));
                } else if constexpr (std::is_same_v<T, double>)
                    value = std::bit_cast<double>(bits);
                else {
                    value = static_cast<T>(bits);
                    if constexpr (std::is_same_v<T, bool>)
                        check(bits <= 1);
                    else
                        check(static_cast<uint64_t>(value) == bits);
                }
            }
            if constexpr (std::is_floating_point_v<T>)
                check(std::isfinite(value) && std::abs(value) < 1.0e15);
        } else
            EngineAccess::visit(*this, value);
    }
};
} // namespace marbls::control
