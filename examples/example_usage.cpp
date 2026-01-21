/*
 * BLAZE HFT FRAMEWORK - Example Usage
 * Shows how to use the library in real trading scenarios
 * Copyright (c) 2026 Blaze Trading Systems
 */

#include <iostream>
#include <thread>
#include <chrono>
#include "../include/blaze.hpp"

using namespace blaze::core;

// Example 1: Market Data Feed Handler
void example_market_data() {
    std::cout << "\n=== Example 1: Market Data Feed ===\n";
    
    // Create a ring buffer for market ticks
    SPSCRingBuffer<MarketTick, 65536> tick_buffer;
    
    // Producer: Simulates receiving ticks from exchange
    std::thread producer([&]() {
        for (int i = 0; i < 100; ++i) {
            MarketTick tick{};
            tick.timestamp = now_ns();
            tick.symbol_id = 1;
            tick.bid_price = 100.0 + (i % 10) * 0.01;
            tick.ask_price = tick.bid_price + 0.01;
            tick.bid_size = 1000;
            tick.ask_size = 1000;
            
            tick_buffer.push(tick);
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    });
    
    // Consumer: Strategy engine processes ticks
    std::thread consumer([&]() {
        int count = 0;
        while (count < 100) {
            MarketTick tick;
            if (tick_buffer.try_pop(tick)) {
                // Process tick - calculate spread
                double spread = tick.ask_price - tick.bid_price;
                if (count % 20 == 0) {
                    std::cout << "  Tick " << count << ": Bid=" << tick.bid_price 
                              << " Ask=" << tick.ask_price << " Spread=" << spread << "\n";
                }
                ++count;
            }
        }
    });
    
    producer.join();
    consumer.join();
    std::cout << "  Processed 100 ticks successfully!\n";
}

// Example 2: Order Pool with Zero Allocations
void example_order_pool() {
    std::cout << "\n=== Example 2: Zero-Allocation Order Pool ===\n";
    
    struct Order {
        uint64_t id;
        double price;
        double quantity;
        bool is_buy;
    };
    
    FixedPool<Order, 1024> order_pool;
    
    std::cout << "  Pool capacity: " << order_pool.capacity() << " orders\n";
    std::cout << "  Initial allocated: " << order_pool.allocated() << "\n";
    
    // Create some orders
    std::vector<Order*> active_orders;
    for (int i = 0; i < 10; ++i) {
        Order* order = order_pool.create(uint64_t(i), 100.0 + i, 1000.0, i % 2 == 0);
        active_orders.push_back(order);
    }
    
    std::cout << "  After creating 10 orders: " << order_pool.allocated() << " allocated\n";
    
    // Release orders
    for (auto* order : active_orders) {
        order_pool.destroy(order);
    }
    
    std::cout << "  After releasing all orders: " << order_pool.allocated() << " allocated\n";
}

// Example 3: Arena for Temporary Allocations
void example_arena() {
    std::cout << "\n=== Example 3: Arena Allocator ===\n";
    
    Arena<65536> arena;  // 64KB arena
    
    std::cout << "  Arena capacity: " << arena.capacity() << " bytes\n";
    
    // Simulate per-tick allocations
    for (int tick = 0; tick < 5; ++tick) {
        // Allocate temporary buffers for this tick
        auto* buffer1 = arena.allocate(1024);
        auto* buffer2 = arena.allocate(512);
        auto* buffer3 = arena.allocate(256);
        
        // Process data...
        (void)buffer1; (void)buffer2; (void)buffer3;
        
        std::cout << "  Tick " << tick << ": Used " << arena.used() << " bytes\n";
        
        // Reset arena for next tick - instant free of all allocations!
        arena.reset();
    }
    
    std::cout << "  After reset: " << arena.used() << " bytes used\n";
}

// Example 4: Latency Measurement
void example_latency() {
    std::cout << "\n=== Example 4: Latency Measurement ===\n";
    
    LatencyStats stats;
    SPSCRingBuffer<int64_t, 1024> buffer;
    
    // Measure push/pop latency
    for (int i = 0; i < 10000; ++i) {
        int64_t start = now_ns();
        buffer.try_push(int64_t(i));
        int64_t v;
        buffer.try_pop(v);
        int64_t end = now_ns();
        
        stats.record(end - start);
    }
    
    std::cout << "  Operations: " << stats.count() << "\n";
    std::cout << "  Min latency: " << stats.min_ns() << " ns\n";
    std::cout << "  Avg latency: " << stats.avg_ns() << " ns\n";
    std::cout << "  Max latency: " << stats.max_ns() << " ns\n";
    std::cout << "  P50 latency: " << stats.percentile(0.50) << " ns\n";
    std::cout << "  P99 latency: " << stats.percentile(0.99) << " ns\n";
}

int main() {
    std::cout << "\n";
    std::cout << "========================================\n";
    std::cout << "  BLAZE HFT FRAMEWORK - Usage Examples\n";
    std::cout << "  Version: " << blaze::VERSION_STRING << "\n";
    std::cout << "========================================\n";
    
    example_market_data();
    example_order_pool();
    example_arena();
    example_latency();
    
    std::cout << "\n========================================\n";
    std::cout << "  All examples completed successfully!\n";
    std::cout << "========================================\n\n";
    
    return 0;
}
