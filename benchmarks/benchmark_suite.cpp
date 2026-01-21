/*
 * BLAZE HFT FRAMEWORK - Comprehensive Benchmark Suite
 * 
 * This benchmark measures real-world performance of all components:
 * - SPSC Ring Buffer (single-threaded and multi-threaded)
 * - MPMC Ring Buffer
 * - Memory Pool allocation
 * - Arena allocator
 * 
 * Methodology:
 * - Warmup phase to prime CPU caches
 * - Multiple iterations for statistical significance
 * - Percentile analysis for tail latency
 * - CSV/JSON export for further analysis
 * 
 * Copyright (c) 2026 Blaze Trading Systems
 */

#include <iostream>
#include <thread>
#include <atomic>
#include <chrono>
#include <vector>

#include "../include/blaze.hpp"
#include "../include/blaze/benchmark/benchmark.hpp"

using namespace blaze::core;
using namespace blaze::benchmark;

// ============================================================================
// CONFIGURATION
// ============================================================================

namespace config {
    constexpr size_t WARMUP_SAMPLES = 10000;
    constexpr size_t BENCHMARK_SAMPLES = 100000;
    constexpr size_t BUFFER_SIZE = 65536;
    constexpr size_t POOL_SIZE = 4096;
}

// ============================================================================
// SPSC BENCHMARKS
// ============================================================================

LatencyCollector benchmark_spsc_push_pop() {
    LatencyCollector collector("SPSC Push+Pop (single thread)", 
                                config::BENCHMARK_SAMPLES, 
                                config::WARMUP_SAMPLES);
    
    SPSCRingBuffer<int64_t, config::BUFFER_SIZE> buffer;
    
    for (size_t i = 0; i < config::WARMUP_SAMPLES + config::BENCHMARK_SAMPLES; ++i) {
        auto start = std::chrono::high_resolution_clock::now();
        
        buffer.try_push(int64_t(i));
        int64_t v;
        buffer.try_pop(v);
        
        auto end = std::chrono::high_resolution_clock::now();
        auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        collector.record(latency);
    }
    
    return collector;
}

LatencyCollector benchmark_spsc_push_only() {
    LatencyCollector collector("SPSC Push only (batch then drain)", 
                                config::BENCHMARK_SAMPLES, 
                                config::WARMUP_SAMPLES);
    
    SPSCRingBuffer<int64_t, config::BUFFER_SIZE> buffer;
    size_t drain_threshold = config::BUFFER_SIZE / 2;
    
    for (size_t i = 0; i < config::WARMUP_SAMPLES + config::BENCHMARK_SAMPLES; ++i) {
        auto start = std::chrono::high_resolution_clock::now();
        buffer.try_push(int64_t(i));
        auto end = std::chrono::high_resolution_clock::now();
        
        auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        collector.record(latency);
        
        // Drain periodically to prevent full buffer
        if (buffer.size_approx() > drain_threshold) {
            int64_t v;
            while (buffer.try_pop(v)) {}
        }
    }
    
    return collector;
}

LatencyCollector benchmark_spsc_pop_only() {
    LatencyCollector collector("SPSC Pop only (pre-filled)", 
                                config::BENCHMARK_SAMPLES, 
                                config::WARMUP_SAMPLES);
    
    SPSCRingBuffer<int64_t, config::BUFFER_SIZE> buffer;
    size_t refill_threshold = config::BUFFER_SIZE / 4;
    
    // Pre-fill
    for (size_t i = 0; i < config::BUFFER_SIZE - 1; ++i) {
        buffer.try_push(int64_t(i));
    }
    
    int64_t refill_counter = 0;
    for (size_t i = 0; i < config::WARMUP_SAMPLES + config::BENCHMARK_SAMPLES; ++i) {
        auto start = std::chrono::high_resolution_clock::now();
        int64_t v;
        buffer.try_pop(v);
        auto end = std::chrono::high_resolution_clock::now();
        
        auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        collector.record(latency);
        
        // Refill periodically
        if (buffer.size_approx() < refill_threshold) {
            while (buffer.size_approx() < config::BUFFER_SIZE - 1) {
                buffer.try_push(refill_counter++);
            }
        }
    }
    
    return collector;
}

LatencyCollector benchmark_spsc_multithread() {
    LatencyCollector collector("SPSC Multi-thread (producer latency)", 
                                config::BENCHMARK_SAMPLES / 10,  // Fewer samples for MT
                                config::WARMUP_SAMPLES / 10);
    
    SPSCRingBuffer<int64_t, config::BUFFER_SIZE> buffer;
    std::atomic<bool> stop{false};
    std::atomic<size_t> consumed{0};
    
    // Consumer thread
    std::thread consumer([&]() {
        int64_t v;
        while (!stop.load(std::memory_order_relaxed) || !buffer.empty_approx()) {
            if (buffer.try_pop(v)) {
                consumed.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });
    
    // Producer with measurement
    const size_t total = (config::WARMUP_SAMPLES + config::BENCHMARK_SAMPLES) / 10;
    for (size_t i = 0; i < total; ++i) {
        auto start = std::chrono::high_resolution_clock::now();
        while (!buffer.try_push(int64_t(i))) {
            BLAZE_CPU_PAUSE();
        }
        auto end = std::chrono::high_resolution_clock::now();
        
        auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        collector.record(latency);
    }
    
    stop.store(true, std::memory_order_relaxed);
    consumer.join();
    
    return collector;
}

// ============================================================================
// MPMC BENCHMARKS
// ============================================================================

LatencyCollector benchmark_mpmc_single() {
    LatencyCollector collector("MPMC Push+Pop (single thread)", 
                                10000,  // Smaller sample for MPMC
                                1000);
    
    MPMCRingBuffer<int64_t, 1024> buffer;  // Smaller buffer
    
    // Simple push-pop test without timing first to verify correctness
    for (int i = 0; i < 100; ++i) {
        buffer.try_push(int64_t(i));
        int64_t v;
        buffer.try_pop(v);
    }
    
    // Now the timed benchmark
    for (size_t i = 0; i < 11000; ++i) {
        auto start = std::chrono::high_resolution_clock::now();
        
        bool pushed = buffer.try_push(int64_t(i));
        int64_t v;
        bool popped = buffer.try_pop(v);
        
        auto end = std::chrono::high_resolution_clock::now();
        
        if (pushed && popped) {
            auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
            collector.record(latency);
        }
    }
    
    return collector;
}

// ============================================================================
// MEMORY POOL BENCHMARKS
// ============================================================================

LatencyCollector benchmark_pool_alloc_dealloc() {
    LatencyCollector collector("FixedPool Alloc+Dealloc", 
                                config::BENCHMARK_SAMPLES, 
                                config::WARMUP_SAMPLES);
    
    struct TestObject { int64_t data[8]; };  // 64 bytes
    FixedPool<TestObject, config::POOL_SIZE> pool;
    
    for (size_t i = 0; i < config::WARMUP_SAMPLES + config::BENCHMARK_SAMPLES; ++i) {
        auto start = std::chrono::high_resolution_clock::now();
        
        TestObject* obj = pool.allocate();
        pool.deallocate(obj);
        
        auto end = std::chrono::high_resolution_clock::now();
        auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        collector.record(latency);
    }
    
    return collector;
}

LatencyCollector benchmark_pool_alloc_only() {
    LatencyCollector collector("FixedPool Alloc only (batch)", 
                                config::POOL_SIZE - 10,  // Limited by pool size
                                100);
    
    struct TestObject { int64_t data[8]; };
    FixedPool<TestObject, config::POOL_SIZE> pool;
    std::vector<TestObject*> allocated;
    allocated.reserve(config::POOL_SIZE);
    
    // Multiple rounds
    for (int round = 0; round < 100; ++round) {
        allocated.clear();
        
        // Allocate all
        for (size_t i = 0; i < config::POOL_SIZE - 1; ++i) {
            auto start = std::chrono::high_resolution_clock::now();
            TestObject* obj = pool.allocate();
            auto end = std::chrono::high_resolution_clock::now();
            
            if (obj) {
                allocated.push_back(obj);
                auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
                collector.record(latency);
            }
        }
        
        // Free all
        for (auto* obj : allocated) {
            pool.deallocate(obj);
        }
    }
    
    return collector;
}

// ============================================================================
// ARENA BENCHMARKS
// ============================================================================

LatencyCollector benchmark_arena_alloc() {
    LatencyCollector collector("Arena Sequential Alloc", 
                                config::BENCHMARK_SAMPLES, 
                                config::WARMUP_SAMPLES);
    
    Arena<1024 * 1024> arena;  // 1MB arena
    
    for (size_t i = 0; i < config::WARMUP_SAMPLES + config::BENCHMARK_SAMPLES; ++i) {
        auto start = std::chrono::high_resolution_clock::now();
        void* p = arena.allocate(64);
        auto end = std::chrono::high_resolution_clock::now();
        
        (void)p;  // Prevent optimization
        
        auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        collector.record(latency);
        
        // Reset when nearly full
        if (arena.available() < 1024) {
            arena.reset();
        }
    }
    
    return collector;
}

LatencyCollector benchmark_arena_batch_reset() {
    LatencyCollector collector("Arena Batch Alloc + Reset", 
                                100000,  // 100 allocations per batch
                                1000);
    
    Arena<1024 * 1024> arena;
    
    for (size_t batch = 0; batch < 101000; ++batch) {
        auto start = std::chrono::high_resolution_clock::now();
        
        // Allocate 100 objects
        for (int i = 0; i < 100; ++i) {
            arena.allocate(64);
        }
        arena.reset();
        
        auto end = std::chrono::high_resolution_clock::now();
        auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        collector.record(latency);
    }
    
    return collector;
}

// ============================================================================
// TIMING UTILITY BENCHMARKS
// ============================================================================

LatencyCollector benchmark_now_ns() {
    LatencyCollector collector("now_ns() call overhead", 
                                config::BENCHMARK_SAMPLES, 
                                config::WARMUP_SAMPLES);
    
    for (size_t i = 0; i < config::WARMUP_SAMPLES + config::BENCHMARK_SAMPLES; ++i) {
        auto start = std::chrono::high_resolution_clock::now();
        volatile int64_t t = now_ns();
        (void)t;
        auto end = std::chrono::high_resolution_clock::now();
        
        auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        collector.record(latency);
    }
    
    return collector;
}

LatencyCollector benchmark_rdtsc() {
    LatencyCollector collector("rdtsc() call overhead", 
                                config::BENCHMARK_SAMPLES, 
                                config::WARMUP_SAMPLES);
    
    for (size_t i = 0; i < config::WARMUP_SAMPLES + config::BENCHMARK_SAMPLES; ++i) {
        auto start = std::chrono::high_resolution_clock::now();
        volatile uint64_t t = rdtsc();
        (void)t;
        auto end = std::chrono::high_resolution_clock::now();
        
        auto latency = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        collector.record(latency);
    }
    
    return collector;
}

// ============================================================================
// MAIN
// ============================================================================

void print_system_info() {
    std::cout << "\n";
    std::cout << "╔══════════════════════════════════════════════════════════════════════════════╗\n";
    std::cout << "║                    BLAZE HFT FRAMEWORK - BENCHMARK SUITE                     ║\n";
    std::cout << "║                           Version " << blaze::VERSION_STRING << "                                      ║\n";
    std::cout << "╚══════════════════════════════════════════════════════════════════════════════╝\n\n";
    
    std::cout << "System Configuration:\n";
    std::cout << "  Cache line size:      " << BLAZE_CACHE_LINE_SIZE << " bytes\n";
    std::cout << "  Warmup samples:       " << config::WARMUP_SAMPLES << "\n";
    std::cout << "  Benchmark samples:    " << config::BENCHMARK_SAMPLES << "\n";
    std::cout << "  Buffer size:          " << config::BUFFER_SIZE << "\n";
    std::cout << "  Pool size:            " << config::POOL_SIZE << "\n";
    std::cout << "\n";
    
    std::cout << "Hardware threads:       " << std::thread::hardware_concurrency() << "\n";
    std::cout << "\n";
}

int main(int argc, char* argv[]) {
    // Set high priority for accurate measurements
    cpu::set_high_priority();
    
    print_system_info();
    
    BenchmarkSuite suite("BLAZE HFT FRAMEWORK BENCHMARKS");
    
    std::cout << "Running benchmarks (this may take a few minutes)...\n\n";
    
    // SPSC Benchmarks
    std::cout << "[1/10] SPSC Push+Pop (single thread)...\n";
    suite.add_result(benchmark_spsc_push_pop());
    
    std::cout << "[2/10] SPSC Push only...\n";
    suite.add_result(benchmark_spsc_push_only());
    
    std::cout << "[3/10] SPSC Pop only...\n";
    suite.add_result(benchmark_spsc_pop_only());
    
    std::cout << "[4/10] SPSC Multi-thread...\n";
    suite.add_result(benchmark_spsc_multithread());
    
    // MPMC Benchmarks
    std::cout << "[5/10] MPMC Push+Pop (single thread)...\n";
    suite.add_result(benchmark_mpmc_single());
    
    // Memory Pool Benchmarks
    std::cout << "[6/10] FixedPool Alloc+Dealloc...\n";
    suite.add_result(benchmark_pool_alloc_dealloc());
    
    std::cout << "[7/10] FixedPool Alloc only...\n";
    suite.add_result(benchmark_pool_alloc_only());
    
    // Arena Benchmarks
    std::cout << "[8/10] Arena Sequential Alloc...\n";
    suite.add_result(benchmark_arena_alloc());
    
    std::cout << "[9/10] Arena Batch + Reset...\n";
    suite.add_result(benchmark_arena_batch_reset());
    
    // Timing Benchmarks
    std::cout << "[10/10] Timing overhead...\n";
    suite.add_result(benchmark_now_ns());
    
    // Print results
    std::cout << "\n";
    suite.print_report();
    suite.print_summary();
    
    // Export results
    suite.export_csv("benchmark_results.csv");
    suite.export_json("benchmark_results.json");
    
    std::cout << "\nResults exported to:\n";
    std::cout << "  - benchmark_results.csv\n";
    std::cout << "  - benchmark_results.json\n";
    std::cout << "\n";
    
    return 0;
}
