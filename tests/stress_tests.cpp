/*
 * BLAZE HFT FRAMEWORK - Stress Test Suite
 * 
 * Validates correctness and stability under heavy load:
 * - Long-running stability tests
 * - Multi-threaded correctness verification
 * - Memory safety checks
 * - Edge case testing
 * 
 * Copyright (c) 2026 Blaze Trading Systems
 */

#include <iostream>
#include <thread>
#include <atomic>
#include <vector>
#include <chrono>
#include <cassert>
#include <random>
#include <set>

#include "../include/blaze.hpp"

using namespace blaze::core;

// ============================================================================
// CONFIGURATION
// ============================================================================

namespace config {
    constexpr size_t STRESS_DURATION_MS = 5000;     // 5 seconds per test
    constexpr size_t MESSAGES_PER_PRODUCER = 100000;
    constexpr int NUM_PRODUCER_THREADS = 4;
    constexpr int NUM_CONSUMER_THREADS = 4;
}

// ============================================================================
// TEST FRAMEWORK
// ============================================================================

int passed_tests = 0;
int failed_tests = 0;

#define STRESS_TEST(name) void stress_##name()
#define RUN_STRESS_TEST(name) do { \
    std::cout << "[STRESS] " #name "... "; \
    std::cout.flush(); \
    try { \
        stress_##name(); \
        std::cout << "PASSED\n"; \
        passed_tests++; \
    } catch (const std::exception& e) { \
        std::cout << "FAILED: " << e.what() << "\n"; \
        failed_tests++; \
    } \
} while(0)

void check(bool condition, const char* msg) {
    if (!condition) {
        throw std::runtime_error(msg);
    }
}

// ============================================================================
// SPSC STRESS TESTS
// ============================================================================

STRESS_TEST(spsc_long_running) {
    SPSCRingBuffer<int64_t, 65536> buffer;
    std::atomic<bool> stop{false};
    std::atomic<int64_t> produced{0};
    std::atomic<int64_t> consumed{0};
    std::atomic<int64_t> sum_produced{0};
    std::atomic<int64_t> sum_consumed{0};
    
    // Producer
    std::thread producer([&]() {
        int64_t value = 0;
        while (!stop.load(std::memory_order_relaxed)) {
            if (buffer.try_push(value)) {
                sum_produced.fetch_add(value, std::memory_order_relaxed);
                produced.fetch_add(1, std::memory_order_relaxed);
                ++value;
            }
        }
    });
    
    // Consumer
    std::thread consumer([&]() {
        int64_t value;
        while (!stop.load(std::memory_order_relaxed) || !buffer.empty_approx()) {
            if (buffer.try_pop(value)) {
                sum_consumed.fetch_add(value, std::memory_order_relaxed);
                consumed.fetch_add(1, std::memory_order_relaxed);
            }
        }
    });
    
    // Run for duration
    std::this_thread::sleep_for(std::chrono::milliseconds(config::STRESS_DURATION_MS));
    stop.store(true, std::memory_order_relaxed);
    
    producer.join();
    consumer.join();
    
    // Drain remaining
    int64_t value;
    while (buffer.try_pop(value)) {
        sum_consumed.fetch_add(value, std::memory_order_relaxed);
        consumed.fetch_add(1, std::memory_order_relaxed);
    }
    
    // Verify
    check(produced.load() == consumed.load(), "Message count mismatch");
    check(sum_produced.load() == sum_consumed.load(), "Sum mismatch - data corruption");
    check(produced.load() > 0, "No messages produced");
}

STRESS_TEST(spsc_sequence_order) {
    SPSCRingBuffer<int64_t, 4096> buffer;
    constexpr int64_t COUNT = 1000000;
    std::atomic<bool> error{false};
    
    // Producer: send sequential numbers
    std::thread producer([&]() {
        for (int64_t i = 0; i < COUNT; ++i) {
            while (!buffer.try_push(i)) {
                BLAZE_CPU_PAUSE();
            }
        }
    });
    
    // Consumer: verify order
    std::thread consumer([&]() {
        int64_t expected = 0;
        while (expected < COUNT) {
            int64_t value;
            if (buffer.try_pop(value)) {
                if (value != expected) {
                    error.store(true, std::memory_order_relaxed);
                    return;
                }
                ++expected;
            }
        }
    });
    
    producer.join();
    consumer.join();
    
    check(!error.load(), "Out-of-order delivery detected");
}

STRESS_TEST(spsc_full_empty_transitions) {
    SPSCRingBuffer<int64_t, 16> buffer;  // Small buffer for frequent transitions
    constexpr int CYCLES = 100000;
    std::atomic<int> completed{0};
    
    // Producer: fill and wait
    std::thread producer([&]() {
        for (int cycle = 0; cycle < CYCLES; ++cycle) {
            // Fill completely
            for (int i = 0; i < 15; ++i) {
                while (!buffer.try_push(int64_t(cycle * 100 + i))) {
                    BLAZE_CPU_PAUSE();
                }
            }
            
            // Wait until somewhat empty
            while (buffer.size_approx() > 8) {
                BLAZE_CPU_PAUSE();
            }
        }
        completed.fetch_add(1, std::memory_order_relaxed);
    });
    
    // Consumer: drain and wait
    std::thread consumer([&]() {
        int64_t total = 0;
        while (completed.load(std::memory_order_relaxed) < 1 || !buffer.empty_approx()) {
            int64_t value;
            if (buffer.try_pop(value)) {
                ++total;
            }
        }
    });
    
    producer.join();
    consumer.join();
}

// ============================================================================
// MPMC STRESS TESTS
// ============================================================================

STRESS_TEST(mpmc_multi_producer) {
    MPMCRingBuffer<int64_t, 4096> buffer;  // Smaller buffer
    constexpr int NUM_PRODUCERS = 2;
    constexpr size_t MSGS_PER_PRODUCER = 10000;  // Smaller count
    
    std::atomic<int64_t> total_pushed{0};
    std::atomic<int64_t> total_popped{0};
    std::atomic<size_t> messages_produced{0};
    std::atomic<bool> producers_done{false};
    
    // Multiple producers
    std::vector<std::thread> producers;
    for (int p = 0; p < NUM_PRODUCERS; ++p) {
        producers.emplace_back([&, p]() {
            for (size_t i = 0; i < MSGS_PER_PRODUCER; ++i) {
                int64_t val = p * int64_t(MSGS_PER_PRODUCER) + int64_t(i) + 1;
                while (!buffer.try_push(val)) {
                    BLAZE_CPU_PAUSE();
                }
                total_pushed.fetch_add(val, std::memory_order_relaxed);
                messages_produced.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    
    // Single consumer - count messages
    constexpr size_t TOTAL_EXPECTED = NUM_PRODUCERS * MSGS_PER_PRODUCER;
    std::thread consumer([&]() {
        size_t consumed = 0;
        while (consumed < TOTAL_EXPECTED) {
            int64_t val;
            if (buffer.try_pop(val)) {
                total_popped.fetch_add(val, std::memory_order_relaxed);
                ++consumed;
            } else if (producers_done.load(std::memory_order_relaxed)) {
                // Producers done, drain remaining
                while (buffer.try_pop(val)) {
                    total_popped.fetch_add(val, std::memory_order_relaxed);
                    ++consumed;
                }
                if (consumed >= TOTAL_EXPECTED) break;
            }
        }
    });
    
    for (auto& t : producers) t.join();
    producers_done.store(true, std::memory_order_relaxed);
    consumer.join();
    
    check(total_pushed.load() == total_popped.load(), "Sum mismatch in MPMC");
}

// ============================================================================
// MEMORY POOL STRESS TESTS
// ============================================================================

STRESS_TEST(pool_concurrent_access) {
    struct TestObj { int64_t data[8]; };
    FixedPool<TestObj, 1024> pool;
    std::atomic<bool> stop{false};
    std::atomic<int64_t> allocs{0};
    std::atomic<int64_t> deallocs{0};
    
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&]() {
            std::vector<TestObj*> local_ptrs;
            local_ptrs.reserve(100);
            std::mt19937 rng(std::random_device{}());
            
            while (!stop.load(std::memory_order_relaxed)) {
                // Randomly allocate or deallocate
                if (local_ptrs.size() < 50 || (local_ptrs.size() < 100 && rng() % 2 == 0)) {
                    TestObj* p = pool.allocate();
                    if (p) {
                        local_ptrs.push_back(p);
                        allocs.fetch_add(1, std::memory_order_relaxed);
                    }
                } else if (!local_ptrs.empty()) {
                    pool.deallocate(local_ptrs.back());
                    local_ptrs.pop_back();
                    deallocs.fetch_add(1, std::memory_order_relaxed);
                }
            }
            
            // Cleanup
            for (auto* p : local_ptrs) {
                pool.deallocate(p);
                deallocs.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    
    std::this_thread::sleep_for(std::chrono::milliseconds(config::STRESS_DURATION_MS));
    stop.store(true, std::memory_order_relaxed);
    
    for (auto& t : threads) t.join();
    
    check(allocs.load() == deallocs.load(), "Allocation/deallocation count mismatch");
    check(pool.allocated() == 0, "Pool leak detected");
}

STRESS_TEST(pool_exhaust_recover) {
    FixedPool<int64_t, 64> pool;
    std::vector<int64_t*> ptrs;
    
    // Exhaust pool
    for (int i = 0; i < 64; ++i) {
        int64_t* p = pool.allocate();
        if (p) {
            ptrs.push_back(p);
        }
    }
    
    check(pool.allocate() == nullptr, "Pool should be exhausted");
    
    // Free half
    for (int i = 0; i < 32; ++i) {
        pool.deallocate(ptrs.back());
        ptrs.pop_back();
    }
    
    // Should be able to allocate again
    for (int i = 0; i < 32; ++i) {
        int64_t* p = pool.allocate();
        check(p != nullptr, "Should be able to allocate after free");
        ptrs.push_back(p);
    }
    
    // Cleanup
    for (auto* p : ptrs) {
        pool.deallocate(p);
    }
    
    check(pool.allocated() == 0, "Pool not empty after cleanup");
}

// ============================================================================
// ARENA STRESS TESTS
// ============================================================================

STRESS_TEST(arena_rapid_reset) {
    Arena<65536> arena;
    
    for (int cycle = 0; cycle < 100000; ++cycle) {
        // Allocate various sizes
        for (int i = 0; i < 100; ++i) {
            void* p = arena.allocate(64);
            check(p != nullptr, "Arena allocation failed");
        }
        
        // Reset
        arena.reset();
        check(arena.used() == 0, "Arena not reset properly");
    }
}

// ============================================================================
// EDGE CASE TESTS
// ============================================================================

STRESS_TEST(spsc_single_element) {
    SPSCRingBuffer<int64_t, 2> buffer;  // Minimum size
    
    for (int i = 0; i < 10000; ++i) {
        check(buffer.try_push(int64_t(i)), "Push failed");
        check(!buffer.try_push(int64_t(i)), "Should be full");
        
        int64_t val;
        check(buffer.try_pop(val), "Pop failed");
        check(val == i, "Value mismatch");
        check(!buffer.try_pop(val), "Should be empty");
    }
}

STRESS_TEST(spsc_power_of_two_boundary) {
    SPSCRingBuffer<int64_t, 256> buffer;
    
    // Push exactly to wrap point
    for (int i = 0; i < 255; ++i) {
        check(buffer.try_push(int64_t(i)), "Push failed before wrap");
    }
    
    // Pop and push across wrap boundary
    for (int i = 0; i < 1000; ++i) {
        int64_t val;
        check(buffer.try_pop(val), "Pop failed");
        check(buffer.try_push(int64_t(255 + i)), "Push failed after wrap");
    }
}

// ============================================================================
// MAIN
// ============================================================================

int main() {
    std::cout << "\n";
    std::cout << "╔══════════════════════════════════════════════════════════════════════════════╗\n";
    std::cout << "║                     BLAZE HFT FRAMEWORK - STRESS TESTS                       ║\n";
    std::cout << "║                          Stability & Correctness                             ║\n";
    std::cout << "╚══════════════════════════════════════════════════════════════════════════════╝\n\n";
    
    std::cout << "Configuration:\n";
    std::cout << "  Duration per test:     " << config::STRESS_DURATION_MS << " ms\n";
    std::cout << "  Messages per producer: " << config::MESSAGES_PER_PRODUCER << "\n";
    std::cout << "  Producer threads:      " << config::NUM_PRODUCER_THREADS << "\n";
    std::cout << "\n";
    
    // SPSC Tests
    std::cout << "=== SPSC Ring Buffer ===\n";
    RUN_STRESS_TEST(spsc_long_running);
    RUN_STRESS_TEST(spsc_sequence_order);
    RUN_STRESS_TEST(spsc_full_empty_transitions);
    
    // MPMC Tests
    std::cout << "\n=== MPMC Ring Buffer ===\n";
    RUN_STRESS_TEST(mpmc_multi_producer);
    
    // Memory Pool Tests
    std::cout << "\n=== Memory Pool ===\n";
    RUN_STRESS_TEST(pool_concurrent_access);
    RUN_STRESS_TEST(pool_exhaust_recover);
    
    // Arena Tests
    std::cout << "\n=== Arena Allocator ===\n";
    RUN_STRESS_TEST(arena_rapid_reset);
    
    // Edge Cases
    std::cout << "\n=== Edge Cases ===\n";
    RUN_STRESS_TEST(spsc_single_element);
    RUN_STRESS_TEST(spsc_power_of_two_boundary);
    
    // Summary
    std::cout << "\n";
    std::cout << "╔══════════════════════════════════════════════════════════════════════════════╗\n";
    if (failed_tests == 0) {
        std::cout << "║                    ALL " << passed_tests << " STRESS TESTS PASSED                              ║\n";
    } else {
        std::cout << "║                    " << failed_tests << " TESTS FAILED                                        ║\n";
    }
    std::cout << "╚══════════════════════════════════════════════════════════════════════════════╝\n\n";
    
    return failed_tests > 0 ? 1 : 0;
}
