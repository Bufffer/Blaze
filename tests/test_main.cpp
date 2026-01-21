/*
 * BLAZE HFT FRAMEWORK - Test Suite
 * Correctness verification for all components
 * Copyright (c) 2026 Blaze Trading Systems
 */

#include <iostream>
#include <thread>
#include <vector>
#include <cassert>
#include <atomic>
#include <random>

#include "../include/blaze.hpp"

using namespace blaze::core;

#define TEST(name) void test_##name()
#define RUN_TEST(name) do { \
    std::cout << "Running: " #name "... "; \
    test_##name(); \
    std::cout << "PASSED\n"; \
    passed++; \
} while(0)

int passed = 0;

// ============================================================================
// SPSC RING BUFFER TESTS
// ============================================================================

TEST(spsc_basic_push_pop) {
    SPSCRingBuffer<int, 16> buffer;
    
    assert(buffer.empty_approx());
    assert(buffer.try_push(42));
    assert(!buffer.empty_approx());
    
    int value;
    assert(buffer.try_pop(value));
    assert(value == 42);
    assert(buffer.empty_approx());
}

TEST(spsc_fill_and_drain) {
    SPSCRingBuffer<int, 16> buffer;
    
    // Fill buffer (capacity is N-1)
    for (int i = 0; i < 15; ++i) {
        assert(buffer.try_push(i));
    }
    assert(buffer.full_approx());
    assert(!buffer.try_push(100)); // Should fail
    
    // Drain buffer
    for (int i = 0; i < 15; ++i) {
        int v;
        assert(buffer.try_pop(v));
        assert(v == i);
    }
    assert(buffer.empty_approx());
}

TEST(spsc_multithread) {
    SPSCRingBuffer<int64_t, 65536> buffer;
    constexpr int64_t COUNT = 1000000;
    std::atomic<bool> producer_done{false};
    int64_t sum_produced = 0, sum_consumed = 0;
    
    std::thread producer([&]() {
        for (int64_t i = 0; i < COUNT; ++i) {
            while (!buffer.try_push(i)) { BLAZE_CPU_PAUSE(); }
            sum_produced += i;
        }
        producer_done = true;
    });
    
    std::thread consumer([&]() {
        int64_t count = 0;
        while (count < COUNT) {
            int64_t v;
            if (buffer.try_pop(v)) {
                sum_consumed += v;
                ++count;
            }
        }
    });
    
    producer.join();
    consumer.join();
    
    assert(sum_produced == sum_consumed);
}

TEST(spsc_bulk_operations) {
    SPSCRingBuffer<int, 64> buffer;
    int data[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    
    size_t pushed = buffer.try_push_bulk(data, 10);
    assert(pushed == 10);
    
    int output[10];
    size_t popped = buffer.try_pop_bulk(output, 10);
    assert(popped == 10);
    
    for (int i = 0; i < 10; ++i) {
        assert(output[i] == data[i]);
    }
}

// ============================================================================
// MPMC RING BUFFER TESTS
// ============================================================================

TEST(mpmc_basic) {
    MPMCRingBuffer<int, 16> buffer;
    
    assert(buffer.try_push(42));
    int v;
    assert(buffer.try_pop(v));
    assert(v == 42);
}

TEST(mpmc_multiproducer) {
    MPMCRingBuffer<int64_t, 1024> buffer;
    constexpr int NUM_PRODUCERS = 2;
    constexpr int64_t PER_PRODUCER = 100;
    std::atomic<int64_t> total_pushed{0};
    
    std::vector<std::thread> producers;
    for (int p = 0; p < NUM_PRODUCERS; ++p) {
        producers.emplace_back([&, p]() {
            for (int64_t i = 0; i < PER_PRODUCER; ++i) {
                int64_t val = p * PER_PRODUCER + i + 1;
                while (!buffer.try_push(val)) { BLAZE_CPU_PAUSE(); }
                total_pushed.fetch_add(val, std::memory_order_relaxed);
            }
        });
    }
    
    for (auto& t : producers) t.join();
    
    int64_t total_popped = 0;
    int64_t v;
    while (buffer.try_pop(v)) {
        total_popped += v;
    }
    
    assert(total_pushed.load() == total_popped);
}

// ============================================================================
// MEMORY POOL TESTS
// ============================================================================

TEST(pool_basic) {
    struct TestObj { int x, y, z; };
    FixedPool<TestObj, 16> pool;
    
    assert(pool.allocated() == 0);
    
    TestObj* obj = pool.allocate();
    assert(obj != nullptr);
    assert(pool.allocated() == 1);
    
    pool.deallocate(obj);
    assert(pool.allocated() == 0);
}

TEST(pool_exhaust) {
    FixedPool<int, 4> pool;
    
    int* p1 = pool.allocate();
    int* p2 = pool.allocate();
    int* p3 = pool.allocate();
    int* p4 = pool.allocate();
    
    assert(p1 && p2 && p3 && p4);
    assert(pool.allocated() == 4);
    assert(pool.allocate() == nullptr); // Pool exhausted
    
    pool.deallocate(p1);
    assert(pool.available() == 1);
    
    int* p5 = pool.allocate();
    assert(p5 != nullptr);
}

TEST(pool_multithread) {
    FixedPool<int64_t, 1024> pool;
    constexpr int NUM_THREADS = 4;
    constexpr int OPS_PER_THREAD = 10000;
    
    std::vector<std::thread> threads;
    for (int t = 0; t < NUM_THREADS; ++t) {
        threads.emplace_back([&]() {
            std::vector<int64_t*> ptrs;
            ptrs.reserve(100);
            
            for (int i = 0; i < OPS_PER_THREAD; ++i) {
                if (ptrs.size() < 100) {
                    int64_t* p = pool.allocate();
                    if (p) ptrs.push_back(p);
                }
                if (!ptrs.empty() && (i % 3 == 0)) {
                    pool.deallocate(ptrs.back());
                    ptrs.pop_back();
                }
            }
            
            for (auto p : ptrs) pool.deallocate(p);
        });
    }
    
    for (auto& t : threads) t.join();
    assert(pool.allocated() == 0);
}

// ============================================================================
// ARENA TESTS
// ============================================================================

TEST(arena_basic) {
    Arena<1024> arena;
    
    void* p1 = arena.allocate(64);
    assert(p1 != nullptr);
    assert(arena.used() >= 64);
    
    void* p2 = arena.allocate(64);
    assert(p2 != nullptr);
    assert(p2 > p1); // Sequential
    
    arena.reset();
    assert(arena.used() == 0);
}

TEST(arena_overflow) {
    Arena<128> arena;
    
    void* p1 = arena.allocate(64);
    void* p2 = arena.allocate(64);
    void* p3 = arena.allocate(64); // Should fail
    
    assert(p1 && p2);
    assert(p3 == nullptr);
}

// ============================================================================
// TIMER TESTS
// ============================================================================

TEST(timer_monotonic) {
    int64_t t1 = now_ns();
    for (volatile int i = 0; i < 1000; ++i); // Busy wait
    int64_t t2 = now_ns();
    
    assert(t2 > t1);
}

TEST(timer_tsc) {
    uint64_t c1 = rdtsc();
    for (volatile int i = 0; i < 1000; ++i);
    uint64_t c2 = rdtsc();
    
    assert(c2 > c1);
}

// ============================================================================
// MAIN
// ============================================================================

int main() {
    std::cout << "\n";
    std::cout << "╔══════════════════════════════════════════════════════════════════╗\n";
    std::cout << "║            BLAZE HFT FRAMEWORK - TEST SUITE                      ║\n";
    std::cout << "╚══════════════════════════════════════════════════════════════════╝\n\n";
    
    // SPSC tests
    RUN_TEST(spsc_basic_push_pop);
    RUN_TEST(spsc_fill_and_drain);
    RUN_TEST(spsc_multithread);
    RUN_TEST(spsc_bulk_operations);
    
    // MPMC tests
    RUN_TEST(mpmc_basic);
    RUN_TEST(mpmc_multiproducer);
    
    // Memory pool tests
    RUN_TEST(pool_basic);
    RUN_TEST(pool_exhaust);
    RUN_TEST(pool_multithread);
    
    // Arena tests
    RUN_TEST(arena_basic);
    RUN_TEST(arena_overflow);
    
    // Timer tests
    RUN_TEST(timer_monotonic);
    RUN_TEST(timer_tsc);
    
    std::cout << "\n╔══════════════════════════════════════════════════════════════════╗\n";
    std::cout << "║  ALL " << passed << " TESTS PASSED                                            ║\n";
    std::cout << "╚══════════════════════════════════════════════════════════════════╝\n\n";
    
    return 0;
}
