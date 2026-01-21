/*
 * BLAZE HFT FRAMEWORK - Professional Benchmark Suite
 * Measures latency in nanoseconds with statistical analysis
 * Copyright (c) 2026 Blaze Trading Systems
 */

#include <iostream>
#include <iomanip>
#include <thread>
#include <vector>
#include <algorithm>
#include <numeric>
#include <cmath>
#include <string>
#include <mutex>
#include <atomic>

#include "../include/blaze.hpp"

using namespace blaze::core;

// Configuration
constexpr size_t WARMUP_ITERATIONS = 10000;
constexpr size_t BENCHMARK_ITERATIONS = 1000000;
constexpr size_t BUFFER_SIZE = 65536;

// Result storage
struct BenchmarkResult {
    std::string name;
    std::vector<int64_t> latencies;
    double min_ns, max_ns, avg_ns, median_ns;
    double p50_ns, p90_ns, p99_ns, p999_ns;
    double stddev_ns;
    uint64_t ops_per_sec;
    
    void calculate() {
        if (latencies.empty()) return;
        std::sort(latencies.begin(), latencies.end());
        
        min_ns = double(latencies.front());
        max_ns = double(latencies.back());
        avg_ns = std::accumulate(latencies.begin(), latencies.end(), 0.0) / latencies.size();
        median_ns = double(latencies[latencies.size() / 2]);
        
        p50_ns = double(latencies[size_t(latencies.size() * 0.50)]);
        p90_ns = double(latencies[size_t(latencies.size() * 0.90)]);
        p99_ns = double(latencies[size_t(latencies.size() * 0.99)]);
        p999_ns = double(latencies[size_t(latencies.size() * 0.999)]);
        
        double sum_sq = 0;
        for (auto l : latencies) sum_sq += (double(l) - avg_ns) * (double(l) - avg_ns);
        stddev_ns = std::sqrt(sum_sq / latencies.size());
        
        ops_per_sec = uint64_t(1e9 / avg_ns);
    }
};

void print_header() {
    std::cout << "\n";
    std::cout << "╔══════════════════════════════════════════════════════════════════════════════╗\n";
    std::cout << "║                     BLAZE HFT FRAMEWORK - BENCHMARK SUITE                     ║\n";
    std::cout << "║                           Ultra Low-Latency Performance                       ║\n";
    std::cout << "╚══════════════════════════════════════════════════════════════════════════════╝\n\n";
}

void print_result(const BenchmarkResult& r) {
    std::cout << "┌─────────────────────────────────────────────────────────────────────────────┐\n";
    std::cout << "│ " << std::left << std::setw(75) << r.name << " │\n";
    std::cout << "├─────────────────────────────────────────────────────────────────────────────┤\n";
    std::cout << "│  Latency (ns)                                                               │\n";
    std::cout << "│    Min: " << std::setw(10) << std::fixed << std::setprecision(1) << r.min_ns
              << "  Max: " << std::setw(10) << r.max_ns
              << "  Avg: " << std::setw(10) << r.avg_ns << "               │\n";
    std::cout << "│    P50: " << std::setw(10) << r.p50_ns
              << "  P90: " << std::setw(10) << r.p90_ns
              << "  P99: " << std::setw(10) << r.p99_ns << "               │\n";
    std::cout << "│    P99.9: " << std::setw(8) << r.p999_ns
              << "  StdDev: " << std::setw(8) << r.stddev_ns << "                                    │\n";
    std::cout << "│  Throughput: " << std::setw(15) << r.ops_per_sec << " ops/sec                                  │\n";
    std::cout << "└─────────────────────────────────────────────────────────────────────────────┘\n\n";
}

// Benchmark: SPSC Ring Buffer Push/Pop
BenchmarkResult benchmark_spsc_single_thread() {
    BenchmarkResult result;
    result.name = "SPSC Ring Buffer - Single Thread Push/Pop";
    result.latencies.reserve(BENCHMARK_ITERATIONS);
    
    SPSCRingBuffer<int64_t, BUFFER_SIZE> buffer;
    
    // Warmup
    for (size_t i = 0; i < WARMUP_ITERATIONS; ++i) {
        buffer.try_push(int64_t(i));
        int64_t v; buffer.try_pop(v);
    }
    
    // Benchmark
    for (size_t i = 0; i < BENCHMARK_ITERATIONS; ++i) {
        int64_t start = now_ns();
        buffer.try_push(int64_t(i));
        int64_t v; buffer.try_pop(v);
        int64_t end = now_ns();
        result.latencies.push_back(end - start);
    }
    
    result.calculate();
    return result;
}

// Benchmark: SPSC Multi-thread
BenchmarkResult benchmark_spsc_multi_thread() {
    BenchmarkResult result;
    result.name = "SPSC Ring Buffer - Producer/Consumer Threads";
    
    SPSCRingBuffer<int64_t, BUFFER_SIZE> buffer;
    std::vector<int64_t> producer_latencies, consumer_latencies;
    producer_latencies.reserve(BENCHMARK_ITERATIONS);
    consumer_latencies.reserve(BENCHMARK_ITERATIONS);
    std::atomic<bool> done{false};
    
    // Consumer thread
    std::thread consumer([&]() {
        int64_t value;
        size_t count = 0;
        while (count < BENCHMARK_ITERATIONS) {
            int64_t start = now_ns();
            if (buffer.try_pop(value)) {
                int64_t end = now_ns();
                consumer_latencies.push_back(end - start);
                ++count;
            }
        }
    });
    
    // Producer
    for (size_t i = 0; i < BENCHMARK_ITERATIONS; ++i) {
        int64_t start = now_ns();
        while (!buffer.try_push(int64_t(i))) { BLAZE_CPU_PAUSE(); }
        int64_t end = now_ns();
        producer_latencies.push_back(end - start);
    }
    
    consumer.join();
    
    result.latencies = std::move(consumer_latencies);
    result.calculate();
    return result;
}

// Benchmark: MPMC
BenchmarkResult benchmark_mpmc() {
    BenchmarkResult result;
    result.name = "MPMC Ring Buffer - 4 Producers, 4 Consumers";
    
    constexpr size_t MPMC_ITERATIONS = 100000;  // Smaller for MPMC
    MPMCRingBuffer<int64_t, BUFFER_SIZE> buffer;
    std::vector<std::thread> threads;
    std::atomic<bool> start{false};
    std::atomic<size_t> items_consumed{0};
    std::vector<int64_t> all_latencies;
    std::mutex lat_mutex;
    
    // Create producers
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&, t]() {
            std::vector<int64_t> local_lat;
            local_lat.reserve(MPMC_ITERATIONS / 4);
            while (!start.load()) BLAZE_CPU_PAUSE();
            for (size_t i = 0; i < MPMC_ITERATIONS / 4; ++i) {
                int64_t s = now_ns();
                while (!buffer.try_push(int64_t(t * 1000000 + i))) { BLAZE_CPU_PAUSE(); }
                local_lat.push_back(now_ns() - s);
            }
            std::lock_guard<std::mutex> lock(lat_mutex);
            all_latencies.insert(all_latencies.end(), local_lat.begin(), local_lat.end());
        });
    }
    
    // Create consumers
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&]() {
            while (!start.load()) BLAZE_CPU_PAUSE();
            while (items_consumed.load(std::memory_order_relaxed) < MPMC_ITERATIONS) {
                int64_t v;
                if (buffer.try_pop(v)) {
                    items_consumed.fetch_add(1, std::memory_order_relaxed);
                }
            }
        });
    }
    
    start.store(true);
    for (auto& th : threads) th.join();
    
    result.latencies = std::move(all_latencies);
    result.calculate();
    return result;
}

// Benchmark: Memory Pool
BenchmarkResult benchmark_memory_pool() {
    BenchmarkResult result;
    result.name = "Fixed Memory Pool - Alloc/Dealloc";
    result.latencies.reserve(BENCHMARK_ITERATIONS);
    
    struct TestObject { int64_t data[8]; };
    FixedPool<TestObject, 1024> pool;
    
    for (size_t i = 0; i < BENCHMARK_ITERATIONS; ++i) {
        int64_t start = now_ns();
        TestObject* obj = pool.allocate();
        pool.deallocate(obj);
        int64_t end = now_ns();
        result.latencies.push_back(end - start);
    }
    
    result.calculate();
    return result;
}

// Benchmark: Arena
BenchmarkResult benchmark_arena() {
    BenchmarkResult result;
    result.name = "Arena Allocator - Sequential Alloc + Reset";
    result.latencies.reserve(BENCHMARK_ITERATIONS / 100);
    
    Arena<1024 * 1024> arena;
    
    for (size_t batch = 0; batch < BENCHMARK_ITERATIONS / 100; ++batch) {
        int64_t start = now_ns();
        for (int i = 0; i < 100; ++i) {
            arena.allocate(64);
        }
        arena.reset();
        int64_t end = now_ns();
        result.latencies.push_back(end - start);
    }
    
    result.calculate();
    return result;
}

int main() {
    print_header();
    
    std::cout << "Configuration:\n";
    std::cout << "  Warmup iterations:    " << WARMUP_ITERATIONS << "\n";
    std::cout << "  Benchmark iterations: " << BENCHMARK_ITERATIONS << "\n";
    std::cout << "  Buffer size:          " << BUFFER_SIZE << "\n";
    std::cout << "  Cache line size:      " << BLAZE_CACHE_LINE_SIZE << " bytes\n\n";
    
    std::cout << "Running benchmarks...\n\n";
    
    print_result(benchmark_spsc_single_thread());
    print_result(benchmark_spsc_multi_thread());
    print_result(benchmark_mpmc());
    print_result(benchmark_memory_pool());
    print_result(benchmark_arena());
    
    std::cout << "╔══════════════════════════════════════════════════════════════════════════════╗\n";
    std::cout << "║                              BENCHMARK COMPLETE                               ║\n";
    std::cout << "╚══════════════════════════════════════════════════════════════════════════════╝\n\n";
    
    return 0;
}
