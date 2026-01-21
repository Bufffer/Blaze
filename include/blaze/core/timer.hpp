/*
 * BLAZE HFT FRAMEWORK - High Resolution Timer
 * Nanosecond precision timing utilities
 * Copyright (c) 2026 Blaze Trading Systems
 */

#ifndef BLAZE_CORE_TIMER_HPP
#define BLAZE_CORE_TIMER_HPP

#pragma once

#include <cstdint>
#include <chrono>

#if defined(_MSC_VER)
    #include <intrin.h>
    #pragma intrinsic(__rdtsc)
#elif defined(__GNUC__) || defined(__clang__)
    #include <x86intrin.h>
#endif

namespace blaze {
namespace core {

/**
 * @brief Ultra-low overhead timestamp using CPU TSC
 * ~10 cycles overhead vs ~100+ for std::chrono
 */
BLAZE_FORCEINLINE uint64_t rdtsc() noexcept {
#if defined(_MSC_VER)
    return __rdtsc();
#else
    return __rdtsc();
#endif
}

BLAZE_FORCEINLINE uint64_t rdtscp() noexcept {
#if defined(_MSC_VER)
    unsigned int aux;
    return __rdtscp(&aux);
#else
    unsigned int aux;
    return __rdtscp(&aux);
#endif
}

/**
 * @brief Get current time in nanoseconds (wall clock)
 */
BLAZE_FORCEINLINE int64_t now_ns() noexcept {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::high_resolution_clock::now().time_since_epoch()).count();
}

BLAZE_FORCEINLINE int64_t now_us() noexcept {
    return std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::high_resolution_clock::now().time_since_epoch()).count();
}

/**
 * @brief Scoped timer for latency measurement
 */
class ScopedTimer {
    int64_t start_;
    int64_t& result_;
public:
    explicit ScopedTimer(int64_t& result) noexcept : start_(now_ns()), result_(result) {}
    ~ScopedTimer() noexcept { result_ = now_ns() - start_; }
};

/**
 * @brief Latency statistics accumulator
 */
class LatencyStats {
    int64_t min_{INT64_MAX}, max_{0}, sum_{0};
    uint64_t count_{0};
    std::array<uint64_t, 100> histogram_{};  // 0-99 microseconds
    
public:
    BLAZE_FORCEINLINE void record(int64_t latency_ns) noexcept {
        if (latency_ns < min_) min_ = latency_ns;
        if (latency_ns > max_) max_ = latency_ns;
        sum_ += latency_ns;
        ++count_;
        size_t bucket = std::min<size_t>(latency_ns / 1000, 99);
        ++histogram_[bucket];
    }
    
    [[nodiscard]] int64_t min_ns() const noexcept { return min_; }
    [[nodiscard]] int64_t max_ns() const noexcept { return max_; }
    [[nodiscard]] double avg_ns() const noexcept { return count_ ? double(sum_) / count_ : 0; }
    [[nodiscard]] uint64_t count() const noexcept { return count_; }
    
    [[nodiscard]] int64_t percentile(double p) const noexcept {
        uint64_t target = uint64_t(count_ * p);
        uint64_t cumulative = 0;
        for (size_t i = 0; i < 100; ++i) {
            cumulative += histogram_[i];
            if (cumulative >= target) return int64_t(i * 1000);
        }
        return max_;
    }
    
    void reset() noexcept {
        min_ = INT64_MAX; max_ = 0; sum_ = 0; count_ = 0;
        histogram_.fill(0);
    }
};

/**
 * @brief TSC calibration for converting cycles to nanoseconds
 */
class TSCCalibrator {
    double ns_per_cycle_{0};
    uint64_t base_tsc_{0};
    int64_t base_ns_{0};
    
public:
    void calibrate(uint64_t sample_ms = 100) {
        uint64_t start_tsc = rdtscp();
        int64_t start_ns = now_ns();
        
        // Busy wait
        int64_t target = start_ns + int64_t(sample_ms * 1000000);
        while (now_ns() < target) { BLAZE_CPU_PAUSE(); }
        
        uint64_t end_tsc = rdtscp();
        int64_t end_ns = now_ns();
        
        ns_per_cycle_ = double(end_ns - start_ns) / double(end_tsc - start_tsc);
        base_tsc_ = end_tsc;
        base_ns_ = end_ns;
    }
    
    [[nodiscard]] int64_t tsc_to_ns(uint64_t tsc) const noexcept {
        return base_ns_ + int64_t(double(tsc - base_tsc_) * ns_per_cycle_);
    }
    
    [[nodiscard]] double cycles_per_ns() const noexcept { return 1.0 / ns_per_cycle_; }
    [[nodiscard]] double ghz() const noexcept { return cycles_per_ns(); }
};

} // namespace core
} // namespace blaze

#endif
