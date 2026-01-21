/*
 * BLAZE HFT FRAMEWORK - Ultra-Low Latency Comparison Benchmark
 * 
 * Compares original vs optimized SPSC buffer
 * Target: Achieve sub-5ns latency
 * 
 * Copyright (c) 2026 Blaze Trading Systems
 */

#include <iostream>
#include <iomanip>
#include <vector>
#include <algorithm>
#include <numeric>
#include <thread>
#include <chrono>

#include "../include/blaze.hpp"

using namespace blaze::core;

// ============================================================================
// HIGH-PRECISION TIMING
// ============================================================================

// Use RDTSC for most accurate measurements
#if defined(_MSC_VER)
#include <intrin.h>
inline uint64_t rdtsc_cycles() { return __rdtsc(); }
#else
inline uint64_t rdtsc_cycles() {
    uint32_t lo, hi;
    __asm__ volatile ("rdtsc" : "=a" (lo), "=d" (hi));
    return (uint64_t(hi) << 32) | lo;
}
#endif

// Calibrate TSC to nanoseconds
double calibrate_tsc_to_ns() {
    auto start_time = std::chrono::high_resolution_clock::now();
    uint64_t start_tsc = rdtsc_cycles();
    
    // Calibration period
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    
    auto end_time = std::chrono::high_resolution_clock::now();
    uint64_t end_tsc = rdtsc_cycles();
    
    auto elapsed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(end_time - start_time).count();
    uint64_t elapsed_cycles = end_tsc - start_tsc;
    
    return double(elapsed_ns) / double(elapsed_cycles);
}

// ============================================================================
// BENCHMARK FUNCTIONS
// ============================================================================

struct BenchResult {
    std::string name;
    double min_ns;
    double avg_ns;
    double p50_ns;
    double p99_ns;
    double p999_ns;
    double max_ns;
    double throughput;
};

template<typename Buffer>
BenchResult benchmark_spsc(const std::string& name, size_t warmup, size_t iterations) {
    Buffer buffer;
    std::vector<double> latencies;
    latencies.reserve(iterations);
    
    double ns_per_cycle = calibrate_tsc_to_ns();
    
    // Warmup
    for (size_t i = 0; i < warmup; ++i) {
        buffer.try_push(int64_t(i));
        int64_t v;
        buffer.try_pop(v);
    }
    
    // Benchmark
    for (size_t i = 0; i < iterations; ++i) {
        uint64_t start = rdtsc_cycles();
        
        buffer.try_push(int64_t(i));
        int64_t v;
        buffer.try_pop(v);
        
        uint64_t end = rdtsc_cycles();
        
        double ns = (end - start) * ns_per_cycle;
        latencies.push_back(ns);
    }
    
    // Calculate statistics
    std::sort(latencies.begin(), latencies.end());
    
    double sum = std::accumulate(latencies.begin(), latencies.end(), 0.0);
    
    BenchResult result;
    result.name = name;
    result.min_ns = latencies.front();
    result.avg_ns = sum / iterations;
    result.p50_ns = latencies[iterations * 50 / 100];
    result.p99_ns = latencies[iterations * 99 / 100];
    result.p999_ns = latencies[iterations * 999 / 1000];
    result.max_ns = latencies.back();
    result.throughput = 1e9 / result.avg_ns;
    
    return result;
}

void print_result(const BenchResult& r) {
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "│ " << std::left << std::setw(30) << r.name
              << "│ " << std::right << std::setw(8) << r.min_ns
              << " │ " << std::setw(8) << r.avg_ns
              << " │ " << std::setw(8) << r.p50_ns
              << " │ " << std::setw(8) << r.p99_ns
              << " │ " << std::setw(12) << std::setprecision(0) << r.throughput
              << " │\n";
}

// ============================================================================
// MAIN
// ============================================================================

int main() {
    std::cout << "\n";
    std::cout << "╔══════════════════════════════════════════════════════════════════════════════════════════════╗\n";
    std::cout << "║                      BLAZE HFT - ULTRA-LOW LATENCY BENCHMARK                                 ║\n";
    std::cout << "║                          Original vs Optimized SPSC Buffer                                   ║\n";
    std::cout << "╚══════════════════════════════════════════════════════════════════════════════════════════════╝\n\n";
    
    std::cout << "Calibrating TSC... ";
    double ns_per_cycle = calibrate_tsc_to_ns();
    std::cout << "Done (" << std::fixed << std::setprecision(4) << ns_per_cycle << " ns/cycle)\n\n";
    
    constexpr size_t WARMUP = 100000;
    constexpr size_t ITERATIONS = 1000000;
    
    std::cout << "Configuration:\n";
    std::cout << "  Warmup iterations:    " << WARMUP << "\n";
    std::cout << "  Benchmark iterations: " << ITERATIONS << "\n";
    std::cout << "  Buffer capacity:      65536\n\n";
    
    std::cout << "Running benchmarks...\n\n";
    
    // Run benchmarks
    std::vector<BenchResult> results;
    
    std::cout << "  [1/6] Original SPSC (64K buffer)... ";
    std::cout.flush();
    results.push_back(benchmark_spsc<SPSCRingBuffer<int64_t, 65536>>("Original SPSC (64K)", WARMUP, ITERATIONS));
    std::cout << "Done\n";
    
    std::cout << "  [2/6] Optimized SPSC v2 (64K buffer)... ";
    std::cout.flush();
    results.push_back(benchmark_spsc<SPSCRingBufferOptimized<int64_t, 65536>>("Optimized v2 (64K)", WARMUP, ITERATIONS));
    std::cout << "Done\n";
    
    std::cout << "  [3/6] Ultra-Fast SPSC v3 (64K buffer)... ";
    std::cout.flush();
    results.push_back(benchmark_spsc<SPSCUltraFast<int64_t, 65536>>("Ultra-Fast v3 (64K)", WARMUP, ITERATIONS));
    std::cout << "Done\n";
    
    std::cout << "  [4/6] Original SPSC (4K buffer)... ";
    std::cout.flush();
    results.push_back(benchmark_spsc<SPSCRingBuffer<int64_t, 4096>>("Original SPSC (4K)", WARMUP, ITERATIONS));
    std::cout << "Done\n";
    
    std::cout << "  [5/6] Optimized SPSC v2 (4K buffer)... ";
    std::cout.flush();
    results.push_back(benchmark_spsc<SPSCRingBufferOptimized<int64_t, 4096>>("Optimized v2 (4K)", WARMUP, ITERATIONS));
    std::cout << "Done\n";
    
    std::cout << "  [6/6] Ultra-Fast SPSC v3 (4K buffer)... ";
    std::cout.flush();
    results.push_back(benchmark_spsc<SPSCUltraFast<int64_t, 4096>>("Ultra-Fast v3 (4K)", WARMUP, ITERATIONS));
    std::cout << "Done\n\n";
    
    // Print results table
    std::cout << "╔════════════════════════════════╦══════════╦══════════╦══════════╦══════════╦══════════════╗\n";
    std::cout << "║ Benchmark                      ║   Min    ║   Avg    ║   P50    ║   P99    ║  Throughput  ║\n";
    std::cout << "║                                ║   (ns)   ║   (ns)   ║   (ns)   ║   (ns)   ║   (ops/sec)  ║\n";
    std::cout << "╠════════════════════════════════╬══════════╬══════════╬══════════╬══════════╬══════════════╣\n";
    
    for (const auto& r : results) {
        print_result(r);
    }
    
    std::cout << "╚════════════════════════════════╩══════════╩══════════╩══════════╩══════════╩══════════════╝\n\n";
    
    // Improvement analysis
    if (results.size() >= 2) {
        double original_avg = results[0].avg_ns;
        double optimized_avg = results[1].avg_ns;
        double improvement = (original_avg - optimized_avg) / original_avg * 100;
        double speedup = original_avg / optimized_avg;
        
        std::cout << "═══════════════════════════════════════════════════════════════════════════════════════════════\n";
        std::cout << "IMPROVEMENT ANALYSIS:\n";
        std::cout << "  Original (64K):  " << std::fixed << std::setprecision(2) << original_avg << " ns\n";
        std::cout << "  Optimized (64K): " << optimized_avg << " ns\n";
        std::cout << "  Improvement:     " << std::setprecision(1) << improvement << "%\n";
        std::cout << "  Speedup:         " << std::setprecision(2) << speedup << "x\n";
        std::cout << "═══════════════════════════════════════════════════════════════════════════════════════════════\n\n";
    }
    
    // Target check
    double best_avg = results[1].avg_ns;
    if (best_avg <= 5.0) {
        std::cout << "🎉 TARGET ACHIEVED! Sub-5ns latency: " << best_avg << " ns\n\n";
    } else if (best_avg <= 10.0) {
        std::cout << "✅ GOOD PROGRESS! Sub-10ns latency: " << best_avg << " ns\n";
        std::cout << "   Target: Sub-5ns\n\n";
    } else {
        std::cout << "⚠️  MORE OPTIMIZATION NEEDED: " << best_avg << " ns\n";
        std::cout << "   Target: Sub-5ns\n\n";
    }
    
    return 0;
}
