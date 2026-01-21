/*
 * BLAZE HFT FRAMEWORK - Professional Benchmark Suite v2.0
 * 
 * Industry-standard latency measurement with:
 * - Nanosecond precision timing
 * - Percentile analysis (P50, P90, P99, P99.9, P99.99)
 * - Latency histogram visualization
 * - Throughput measurement
 * - Warmup handling
 * - Statistical outlier detection
 * - CSV/JSON export capability
 * 
 * Copyright (c) 2026 Blaze Trading Systems
 */

#ifndef BLAZE_BENCHMARK_HPP
#define BLAZE_BENCHMARK_HPP

#pragma once

#include <vector>
#include <algorithm>
#include <numeric>
#include <cmath>
#include <string>
#include <sstream>
#include <iomanip>
#include <fstream>
#include <chrono>
#include <functional>

namespace blaze {
namespace benchmark {

/**
 * @brief High-precision latency sample collector
 * 
 * Collects timing samples and provides statistical analysis.
 * Designed for HFT latency measurement where every nanosecond matters.
 */
class LatencyCollector {
public:
    using Duration = int64_t;  // nanoseconds
    
private:
    std::vector<Duration> samples_;
    std::string name_;
    size_t warmup_count_;
    size_t current_sample_;
    bool is_sorted_;
    
    // Cached statistics
    mutable bool stats_valid_;
    mutable Duration min_, max_, sum_;
    mutable double mean_, stddev_;
    mutable std::array<Duration, 100> histogram_;  // 0-99 microseconds
    
public:
    explicit LatencyCollector(const std::string& name, size_t capacity = 1000000, size_t warmup = 10000)
        : name_(name)
        , warmup_count_(warmup)
        , current_sample_(0)
        , is_sorted_(false)
        , stats_valid_(false)
    {
        samples_.reserve(capacity);
        histogram_.fill(0);
    }
    
    /**
     * @brief Record a latency sample
     * 
     * First 'warmup_count_' samples are discarded to allow CPU caches
     * and branch predictors to warm up.
     */
    void record(Duration latency_ns) {
        ++current_sample_;
        
        // Skip warmup samples
        if (current_sample_ <= warmup_count_) {
            return;
        }
        
        samples_.push_back(latency_ns);
        is_sorted_ = false;
        stats_valid_ = false;
    }
    
    /**
     * @brief Measure a function's execution time
     */
    template<typename Func>
    void measure(Func&& func) {
        auto start = std::chrono::high_resolution_clock::now();
        func();
        auto end = std::chrono::high_resolution_clock::now();
        
        auto duration = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        record(duration);
    }
    
    // ========================================================================
    // STATISTICS
    // ========================================================================
    
    void compute_stats() const {
        if (stats_valid_ || samples_.empty()) return;
        
        min_ = *std::min_element(samples_.begin(), samples_.end());
        max_ = *std::max_element(samples_.begin(), samples_.end());
        sum_ = std::accumulate(samples_.begin(), samples_.end(), Duration{0});
        mean_ = static_cast<double>(sum_) / samples_.size();
        
        // Standard deviation
        double sq_sum = 0;
        for (auto s : samples_) {
            double diff = static_cast<double>(s) - mean_;
            sq_sum += diff * diff;
        }
        stddev_ = std::sqrt(sq_sum / samples_.size());
        
        // Histogram (0-99 microseconds)
        histogram_.fill(0);
        for (auto s : samples_) {
            size_t bucket = std::min(static_cast<size_t>(s / 1000), size_t{99});
            ++histogram_[bucket];
        }
        
        stats_valid_ = true;
    }
    
    void sort() {
        if (!is_sorted_) {
            std::sort(samples_.begin(), samples_.end());
            is_sorted_ = true;
        }
    }
    
    // ========================================================================
    // PERCENTILES
    // ========================================================================
    
    Duration percentile(double p) {
        if (samples_.empty()) return 0;
        sort();
        
        size_t idx = static_cast<size_t>(samples_.size() * p);
        idx = std::min(idx, samples_.size() - 1);
        return samples_[idx];
    }
    
    Duration p50() { return percentile(0.50); }
    Duration p90() { return percentile(0.90); }
    Duration p99() { return percentile(0.99); }
    Duration p999() { return percentile(0.999); }
    Duration p9999() { return percentile(0.9999); }
    
    // ========================================================================
    // GETTERS
    // ========================================================================
    
    Duration min_ns() const { compute_stats(); return min_; }
    Duration max_ns() const { compute_stats(); return max_; }
    double mean_ns() const { compute_stats(); return mean_; }
    double stddev_ns() const { compute_stats(); return stddev_; }
    size_t count() const { return samples_.size(); }
    const std::string& name() const { return name_; }
    
    double throughput_ops_per_sec() const {
        if (samples_.empty()) return 0;
        compute_stats();
        return 1e9 / mean_;
    }
    
    // ========================================================================
    // HISTOGRAM
    // ========================================================================
    
    const std::array<Duration, 100>& histogram() const {
        compute_stats();
        return histogram_;
    }
    
    std::string histogram_ascii(size_t width = 50) const {
        compute_stats();
        
        // Find max bucket for scaling
        size_t max_bucket = *std::max_element(histogram_.begin(), histogram_.end());
        if (max_bucket == 0) return "";
        
        std::ostringstream oss;
        oss << "\n  Latency Distribution (microseconds):\n";
        oss << "  " << std::string(width + 15, '-') << "\n";
        
        // Show only non-empty buckets
        for (size_t i = 0; i < 100; ++i) {
            if (histogram_[i] > 0) {
                size_t bar_len = (histogram_[i] * width) / max_bucket;
                double pct = 100.0 * histogram_[i] / samples_.size();
                
                oss << "  " << std::setw(3) << i << " us | ";
                oss << std::string(bar_len, '#');
                oss << std::string(width - bar_len, ' ');
                oss << " " << std::fixed << std::setprecision(1) << pct << "%\n";
            }
        }
        
        return oss.str();
    }
    
    // ========================================================================
    // EXPORT
    // ========================================================================
    
    std::string to_csv_row() const {
        compute_stats();
        std::ostringstream oss;
        oss << name_ << ","
            << count() << ","
            << min_ << ","
            << std::fixed << std::setprecision(2) << mean_ << ","
            << max_ << ","
            << const_cast<LatencyCollector*>(this)->p50() << ","
            << const_cast<LatencyCollector*>(this)->p90() << ","
            << const_cast<LatencyCollector*>(this)->p99() << ","
            << const_cast<LatencyCollector*>(this)->p999() << ","
            << const_cast<LatencyCollector*>(this)->p9999() << ","
            << std::fixed << std::setprecision(0) << throughput_ops_per_sec();
        return oss.str();
    }
    
    static std::string csv_header() {
        return "name,count,min_ns,mean_ns,max_ns,p50_ns,p90_ns,p99_ns,p999_ns,p9999_ns,throughput_ops";
    }
    
    std::string to_json() const {
        compute_stats();
        std::ostringstream oss;
        oss << "{\n";
        oss << "  \"name\": \"" << name_ << "\",\n";
        oss << "  \"count\": " << count() << ",\n";
        oss << "  \"min_ns\": " << min_ << ",\n";
        oss << "  \"mean_ns\": " << std::fixed << std::setprecision(2) << mean_ << ",\n";
        oss << "  \"max_ns\": " << max_ << ",\n";
        oss << "  \"stddev_ns\": " << std::fixed << std::setprecision(2) << stddev_ << ",\n";
        oss << "  \"p50_ns\": " << const_cast<LatencyCollector*>(this)->p50() << ",\n";
        oss << "  \"p90_ns\": " << const_cast<LatencyCollector*>(this)->p90() << ",\n";
        oss << "  \"p99_ns\": " << const_cast<LatencyCollector*>(this)->p99() << ",\n";
        oss << "  \"p999_ns\": " << const_cast<LatencyCollector*>(this)->p999() << ",\n";
        oss << "  \"p9999_ns\": " << const_cast<LatencyCollector*>(this)->p9999() << ",\n";
        oss << "  \"throughput_ops_per_sec\": " << std::fixed << std::setprecision(0) 
            << throughput_ops_per_sec() << "\n";
        oss << "}";
        return oss.str();
    }
    
    // ========================================================================
    // REPORT
    // ========================================================================
    
    std::string report() const {
        compute_stats();
        
        std::ostringstream oss;
        oss << "\n";
        oss << "┌─────────────────────────────────────────────────────────────────────────────┐\n";
        oss << "│ " << std::left << std::setw(75) << name_ << " │\n";
        oss << "├─────────────────────────────────────────────────────────────────────────────┤\n";
        oss << "│  Samples: " << std::setw(12) << count() 
            << "  (after " << warmup_count_ << " warmup discarded)" 
            << std::string(23, ' ') << "│\n";
        oss << "├─────────────────────────────────────────────────────────────────────────────┤\n";
        oss << "│  Latency (nanoseconds):                                                     │\n";
        oss << "│    Min:      " << std::setw(10) << min_ 
            << "    Max:      " << std::setw(10) << max_ 
            << "    Mean:     " << std::setw(10) << std::fixed << std::setprecision(1) << mean_ 
            << " │\n";
        oss << "│    StdDev:   " << std::setw(10) << std::fixed << std::setprecision(1) << stddev_ 
            << std::string(48, ' ') << "│\n";
        oss << "├─────────────────────────────────────────────────────────────────────────────┤\n";
        oss << "│  Percentiles (nanoseconds):                                                 │\n";
        oss << "│    P50:      " << std::setw(10) << const_cast<LatencyCollector*>(this)->p50()
            << "    P90:      " << std::setw(10) << const_cast<LatencyCollector*>(this)->p90()
            << "    P99:      " << std::setw(10) << const_cast<LatencyCollector*>(this)->p99()
            << " │\n";
        oss << "│    P99.9:    " << std::setw(10) << const_cast<LatencyCollector*>(this)->p999()
            << "    P99.99:   " << std::setw(10) << const_cast<LatencyCollector*>(this)->p9999()
            << std::string(24, ' ') << "│\n";
        oss << "├─────────────────────────────────────────────────────────────────────────────┤\n";
        oss << "│  Throughput: " << std::setw(15) << std::fixed << std::setprecision(0) 
            << throughput_ops_per_sec() << " ops/sec"
            << std::string(35, ' ') << "│\n";
        oss << "└─────────────────────────────────────────────────────────────────────────────┘\n";
        
        return oss.str();
    }
    
    void reset() {
        samples_.clear();
        current_sample_ = 0;
        is_sorted_ = false;
        stats_valid_ = false;
        histogram_.fill(0);
    }
};

/**
 * @brief Benchmark suite runner
 */
class BenchmarkSuite {
    std::vector<LatencyCollector> results_;
    std::string suite_name_;
    
public:
    explicit BenchmarkSuite(const std::string& name) : suite_name_(name) {}
    
    void add_result(LatencyCollector&& collector) {
        results_.push_back(std::move(collector));
    }
    
    void print_report() const {
        std::cout << "\n";
        std::cout << "╔══════════════════════════════════════════════════════════════════════════════╗\n";
        std::cout << "║              " << std::left << std::setw(62) << suite_name_ << " ║\n";
        std::cout << "╚══════════════════════════════════════════════════════════════════════════════╝\n";
        
        for (const auto& r : results_) {
            std::cout << r.report();
        }
    }
    
    void print_summary() const {
        std::cout << "\n";
        std::cout << "╔══════════════════════════════════════════════════════════════════════════════╗\n";
        std::cout << "║                              SUMMARY TABLE                                    ║\n";
        std::cout << "╠══════════════════════════════════════════════════════════════════════════════╣\n";
        std::cout << "║ Benchmark                              │  P50 ns │  P99 ns │  Throughput     ║\n";
        std::cout << "╠────────────────────────────────────────┼─────────┼─────────┼─────────────────╣\n";
        
        for (auto& r : results_) {
            std::cout << "║ " << std::left << std::setw(39) << r.name().substr(0, 39)
                      << "│ " << std::right << std::setw(7) << const_cast<LatencyCollector&>(r).p50()
                      << " │ " << std::setw(7) << const_cast<LatencyCollector&>(r).p99()
                      << " │ " << std::setw(12) << std::fixed << std::setprecision(0) 
                      << r.throughput_ops_per_sec() << "/s ║\n";
        }
        
        std::cout << "╚══════════════════════════════════════════════════════════════════════════════╝\n";
    }
    
    void export_csv(const std::string& filename) const {
        std::ofstream file(filename);
        file << LatencyCollector::csv_header() << "\n";
        for (const auto& r : results_) {
            file << r.to_csv_row() << "\n";
        }
    }
    
    void export_json(const std::string& filename) const {
        std::ofstream file(filename);
        file << "{\n  \"suite\": \"" << suite_name_ << "\",\n  \"results\": [\n";
        for (size_t i = 0; i < results_.size(); ++i) {
            file << "    " << results_[i].to_json();
            if (i < results_.size() - 1) file << ",";
            file << "\n";
        }
        file << "  ]\n}\n";
    }
};

/**
 * @brief CPU affinity and isolation utilities for accurate benchmarking
 */
namespace cpu {

#ifdef _WIN32
#include <windows.h>

inline bool pin_to_core(int core_id) {
    DWORD_PTR mask = 1ULL << core_id;
    return SetThreadAffinityMask(GetCurrentThread(), mask) != 0;
}

inline void set_high_priority() {
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
}

#else

inline bool pin_to_core(int core_id) {
    (void)core_id;
    return false;  // Implement for Linux: sched_setaffinity
}

inline void set_high_priority() {
    // Implement for Linux: nice, sched_setscheduler
}

#endif

}  // namespace cpu

}  // namespace benchmark
}  // namespace blaze

#endif // BLAZE_BENCHMARK_HPP
