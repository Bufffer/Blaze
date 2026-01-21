/*
 * BLAZE HFT FRAMEWORK - Ultra-Optimized SPSC Ring Buffer v2.0
 * 
 * Target: Sub-5 nanosecond latency
 * 
 * Optimizations Applied:
 * 1. Compile-time everything (constexpr, consteval)
 * 2. Cache-line optimized memory layout
 * 3. Hardware prefetching hints
 * 4. Aggressive inlining
 * 5. Relaxed memory ordering where safe
 * 6. Branchless operations
 * 7. Template metaprogramming for zero-overhead abstractions
 * 
 * Copyright (c) 2026 Blaze Trading Systems
 */

#ifndef BLAZE_CORE_SPSC_OPTIMIZED_HPP
#define BLAZE_CORE_SPSC_OPTIMIZED_HPP

#pragma once

#include <atomic>
#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <new>

// ============================================================================
// COMPILER & PLATFORM INTRINSICS
// ============================================================================

#if defined(_MSC_VER)
    #define BLAZE_COMPILER_MSVC 1
    #define BLAZE_FORCEINLINE __forceinline
    #define BLAZE_NOINLINE __declspec(noinline)
    #define BLAZE_RESTRICT __restrict
    #define BLAZE_ALIGNAS(x) __declspec(align(x))
    #include <intrin.h>
    #pragma intrinsic(_mm_pause)
    #pragma intrinsic(_mm_prefetch)
    #define BLAZE_CPU_PAUSE() _mm_pause()
    #define BLAZE_PREFETCH_READ(addr) _mm_prefetch(reinterpret_cast<const char*>(addr), _MM_HINT_T0)
    #define BLAZE_PREFETCH_WRITE(addr) _mm_prefetch(reinterpret_cast<const char*>(addr), _MM_HINT_T0)
    #define BLAZE_LIKELY(x)   (x)
    #define BLAZE_UNLIKELY(x) (x)
#elif defined(__GNUC__) || defined(__clang__)
    #define BLAZE_COMPILER_GCC 1
    #define BLAZE_FORCEINLINE __attribute__((always_inline)) inline
    #define BLAZE_NOINLINE __attribute__((noinline))
    #define BLAZE_RESTRICT __restrict__
    #define BLAZE_ALIGNAS(x) __attribute__((aligned(x)))
    #define BLAZE_CPU_PAUSE() __builtin_ia32_pause()
    #define BLAZE_PREFETCH_READ(addr) __builtin_prefetch(addr, 0, 3)
    #define BLAZE_PREFETCH_WRITE(addr) __builtin_prefetch(addr, 1, 3)
    #define BLAZE_LIKELY(x)   __builtin_expect(!!(x), 1)
    #define BLAZE_UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
    #define BLAZE_FORCEINLINE inline
    #define BLAZE_NOINLINE
    #define BLAZE_RESTRICT
    #define BLAZE_CPU_PAUSE() ((void)0)
    #define BLAZE_PREFETCH_READ(addr) ((void)0)
    #define BLAZE_PREFETCH_WRITE(addr) ((void)0)
    #define BLAZE_LIKELY(x)   (x)
    #define BLAZE_UNLIKELY(x) (x)
#endif

// Cache line size - critical for false sharing prevention
#ifndef BLAZE_CACHE_LINE_SIZE
    #define BLAZE_CACHE_LINE_SIZE 64
#endif

namespace blaze {
namespace core {

// ============================================================================
// COMPILE-TIME UTILITIES (C++20)
// ============================================================================

/**
 * @brief Compile-time power of 2 check
 */
template<typename T>
consteval bool is_power_of_2_v(T n) noexcept {
    return n > 0 && (n & (n - 1)) == 0;
}

/**
 * @brief Compile-time log2 for power of 2
 */
template<std::size_t N>
consteval std::size_t log2_v() noexcept {
    static_assert(is_power_of_2_v(N), "N must be power of 2");
    std::size_t result = 0;
    std::size_t n = N;
    while (n > 1) { n >>= 1; ++result; }
    return result;
}

/**
 * @brief Compile-time mask calculation
 */
template<std::size_t Capacity>
consteval std::size_t mask_v() noexcept {
    return Capacity - 1;
}

// ============================================================================
// ULTRA-OPTIMIZED SPSC RING BUFFER
// ============================================================================

/**
 * @brief Ultra-low latency SPSC ring buffer
 * 
 * Target: Sub-5 nanosecond push/pop operations
 * 
 * Key optimizations:
 * 1. Separate cache lines for producer/consumer indices
 * 2. Cached copies of remote indices (avoid cache-line bouncing)
 * 3. Relaxed memory ordering on fast path
 * 4. Compile-time capacity and mask calculations
 * 5. Hardware prefetching for next elements
 * 6. Branchless index updates
 * 
 * Memory Layout (optimized to minimize cache misses):
 * 
 *   Cache Line 0: [head | cached_tail | padding...]  ← Producer writes
 *   Cache Line 1: [tail | cached_head | padding...]  ← Consumer writes  
 *   Cache Line 2+: [buffer elements...]              ← Both access
 * 
 * @tparam T Element type
 * @tparam Capacity Buffer capacity (must be power of 2, >= 2)
 */
template<typename T, std::size_t Capacity>
class alignas(BLAZE_CACHE_LINE_SIZE) SPSCRingBufferOptimized {
    // ========================================================================
    // COMPILE-TIME VALIDATION
    // ========================================================================
    static_assert(is_power_of_2_v(Capacity), 
        "Capacity must be power of 2 for branchless modulo");
    static_assert(Capacity >= 2, 
        "Capacity must be at least 2");
    static_assert(Capacity <= (1ULL << 30), 
        "Capacity too large");

public:
    using value_type = T;
    using size_type = std::size_t;
    
    // Compile-time constants
    static constexpr size_type capacity = Capacity;
    static constexpr size_type MASK = mask_v<Capacity>();
    static constexpr size_type SHIFT = log2_v<Capacity>();

private:
    // ========================================================================
    // CACHE-OPTIMIZED MEMORY LAYOUT
    // ========================================================================
    
    // Producer state - isolated on its own cache line
    // Only written by producer thread
    struct alignas(BLAZE_CACHE_LINE_SIZE) ProducerState {
        std::atomic<size_type> head{0};     // Next write position (atomic for consumer visibility)
        size_type cached_tail{0};            // Local cache of tail (non-atomic, producer-only)
        
        // Padding to fill cache line
        char padding[BLAZE_CACHE_LINE_SIZE - sizeof(std::atomic<size_type>) - sizeof(size_type)];
    } producer_;
    
    // Consumer state - isolated on its own cache line
    // Only written by consumer thread
    struct alignas(BLAZE_CACHE_LINE_SIZE) ConsumerState {
        std::atomic<size_type> tail{0};     // Next read position (atomic for producer visibility)
        size_type cached_head{0};            // Local cache of head (non-atomic, consumer-only)
        
        // Padding to fill cache line
        char padding[BLAZE_CACHE_LINE_SIZE - sizeof(std::atomic<size_type>) - sizeof(size_type)];
    } consumer_;
    
    // Buffer storage - cache-line aligned for optimal access
    alignas(BLAZE_CACHE_LINE_SIZE) T buffer_[Capacity];

public:
    // ========================================================================
    // CONSTRUCTORS
    // ========================================================================
    
    constexpr SPSCRingBufferOptimized() noexcept = default;
    ~SPSCRingBufferOptimized() = default;
    
    // Non-copyable, non-movable
    SPSCRingBufferOptimized(const SPSCRingBufferOptimized&) = delete;
    SPSCRingBufferOptimized& operator=(const SPSCRingBufferOptimized&) = delete;
    SPSCRingBufferOptimized(SPSCRingBufferOptimized&&) = delete;
    SPSCRingBufferOptimized& operator=(SPSCRingBufferOptimized&&) = delete;
    
    // ========================================================================
    // PRODUCER API - ULTRA LOW LATENCY
    // ========================================================================
    
    /**
     * @brief Try to push an element (non-blocking)
     * 
     * Optimizations:
     * - Uses cached tail to avoid atomic load on fast path
     * - Relaxed load for head (same thread)
     * - Release store for head (publish to consumer)
     * - Prefetch next buffer slot
     * 
     * @param value Value to push (perfect forwarding)
     * @return true if successful, false if buffer is full
     * 
     * Target latency: 2-3 nanoseconds (cache-hot)
     */
    template<typename U>
    BLAZE_FORCEINLINE bool try_push(U&& value) noexcept {
        // 1. Load current head (relaxed - same thread)
        const size_type head = producer_.head.load(std::memory_order_relaxed);
        
        // 2. Calculate next position using branchless mask
        const size_type next_head = (head + 1) & MASK;
        
        // 3. FAST PATH: Check against cached tail (no atomic load!)
        if (BLAZE_LIKELY(next_head != producer_.cached_tail)) {
            // 4. Prefetch next write location (hide memory latency)
            BLAZE_PREFETCH_WRITE(&buffer_[(next_head + 1) & MASK]);
            
            // 5. Write element (in-place construction for complex types)
            buffer_[head] = std::forward<U>(value);
            
            // 6. Publish head to consumer (release - makes write visible)
            producer_.head.store(next_head, std::memory_order_release);
            
            return true;
        }
        
        // 7. SLOW PATH: Reload tail from consumer (cache miss likely)
        producer_.cached_tail = consumer_.tail.load(std::memory_order_acquire);
        
        if (next_head == producer_.cached_tail) {
            return false;  // Buffer is full
        }
        
        // 8. Buffer has space, proceed with write
        BLAZE_PREFETCH_WRITE(&buffer_[(next_head + 1) & MASK]);
        buffer_[head] = std::forward<U>(value);
        producer_.head.store(next_head, std::memory_order_release);
        
        return true;
    }
    
    /**
     * @brief Push with busy-wait (blocking)
     */
    template<typename U>
    BLAZE_FORCEINLINE void push(U&& value) noexcept {
        while (BLAZE_UNLIKELY(!try_push(std::forward<U>(value)))) {
            BLAZE_CPU_PAUSE();
        }
    }
    
    /**
     * @brief Construct element in-place (zero-copy)
     */
    template<typename... Args>
    BLAZE_FORCEINLINE bool try_emplace(Args&&... args) noexcept {
        const size_type head = producer_.head.load(std::memory_order_relaxed);
        const size_type next_head = (head + 1) & MASK;
        
        if (BLAZE_LIKELY(next_head != producer_.cached_tail)) {
            BLAZE_PREFETCH_WRITE(&buffer_[(next_head + 1) & MASK]);
            new (&buffer_[head]) T(std::forward<Args>(args)...);
            producer_.head.store(next_head, std::memory_order_release);
            return true;
        }
        
        producer_.cached_tail = consumer_.tail.load(std::memory_order_acquire);
        if (next_head == producer_.cached_tail) {
            return false;
        }
        
        BLAZE_PREFETCH_WRITE(&buffer_[(next_head + 1) & MASK]);
        new (&buffer_[head]) T(std::forward<Args>(args)...);
        producer_.head.store(next_head, std::memory_order_release);
        return true;
    }
    
    // ========================================================================
    // CONSUMER API - ULTRA LOW LATENCY
    // ========================================================================
    
    /**
     * @brief Try to pop an element (non-blocking)
     * 
     * Optimizations:
     * - Uses cached head to avoid atomic load on fast path
     * - Prefetch next read location
     * - Move semantics for efficiency
     * 
     * @param value Output value
     * @return true if successful, false if buffer is empty
     * 
     * Target latency: 2-3 nanoseconds (cache-hot)
     */
    BLAZE_FORCEINLINE bool try_pop(T& value) noexcept {
        // 1. Load current tail (relaxed - same thread)
        const size_type tail = consumer_.tail.load(std::memory_order_relaxed);
        
        // 2. FAST PATH: Check against cached head
        if (BLAZE_LIKELY(tail != consumer_.cached_head)) {
            // 3. Prefetch next read location
            BLAZE_PREFETCH_READ(&buffer_[(tail + 1) & MASK]);
            
            // 4. Read element (move for efficiency)
            value = std::move(buffer_[tail]);
            
            // 5. Publish tail to producer (release)
            consumer_.tail.store((tail + 1) & MASK, std::memory_order_release);
            
            return true;
        }
        
        // 6. SLOW PATH: Reload head from producer
        consumer_.cached_head = producer_.head.load(std::memory_order_acquire);
        
        if (tail == consumer_.cached_head) {
            return false;  // Buffer is empty
        }
        
        // 7. Buffer has data, proceed with read
        BLAZE_PREFETCH_READ(&buffer_[(tail + 1) & MASK]);
        value = std::move(buffer_[tail]);
        consumer_.tail.store((tail + 1) & MASK, std::memory_order_release);
        
        return true;
    }
    
    /**
     * @brief Pop with busy-wait (blocking)
     */
    BLAZE_FORCEINLINE T pop() noexcept {
        T value;
        while (BLAZE_UNLIKELY(!try_pop(value))) {
            BLAZE_CPU_PAUSE();
        }
        return value;
    }
    
    /**
     * @brief Peek at front element without removing
     */
    BLAZE_FORCEINLINE T* try_peek() noexcept {
        const size_type tail = consumer_.tail.load(std::memory_order_relaxed);
        
        if (BLAZE_LIKELY(tail != consumer_.cached_head)) {
            return &buffer_[tail];
        }
        
        consumer_.cached_head = producer_.head.load(std::memory_order_acquire);
        if (tail == consumer_.cached_head) {
            return nullptr;
        }
        
        return &buffer_[tail];
    }
    
    /**
     * @brief Consume the peeked element (call after try_peek)
     */
    BLAZE_FORCEINLINE void consume() noexcept {
        const size_type tail = consumer_.tail.load(std::memory_order_relaxed);
        consumer_.tail.store((tail + 1) & MASK, std::memory_order_release);
    }
    
    // ========================================================================
    // BULK OPERATIONS
    // ========================================================================
    
    /**
     * @brief Bulk push multiple elements
     * @return Number of elements actually pushed
     */
    BLAZE_FORCEINLINE size_type try_push_bulk(const T* BLAZE_RESTRICT data, size_type count) noexcept {
        const size_type head = producer_.head.load(std::memory_order_relaxed);
        
        // Calculate available space
        producer_.cached_tail = consumer_.tail.load(std::memory_order_acquire);
        const size_type available = (producer_.cached_tail - head - 1) & MASK;
        
        count = (count < available) ? count : available;
        if (count == 0) return 0;
        
        // Copy elements (wrap-aware)
        const size_type first_chunk = ((Capacity - head) < count) ? (Capacity - head) : count;
        
        // Fast memcpy for trivially copyable types
        if constexpr (std::is_trivially_copyable_v<T>) {
            std::memcpy(&buffer_[head], data, first_chunk * sizeof(T));
            if (count > first_chunk) {
                std::memcpy(&buffer_[0], data + first_chunk, (count - first_chunk) * sizeof(T));
            }
        } else {
            for (size_type i = 0; i < first_chunk; ++i) {
                buffer_[(head + i) & MASK] = data[i];
            }
            for (size_type i = first_chunk; i < count; ++i) {
                buffer_[(head + i) & MASK] = data[i];
            }
        }
        
        producer_.head.store((head + count) & MASK, std::memory_order_release);
        return count;
    }
    
    /**
     * @brief Bulk pop multiple elements
     * @return Number of elements actually popped
     */
    BLAZE_FORCEINLINE size_type try_pop_bulk(T* BLAZE_RESTRICT data, size_type max_count) noexcept {
        const size_type tail = consumer_.tail.load(std::memory_order_relaxed);
        
        // Calculate available elements
        consumer_.cached_head = producer_.head.load(std::memory_order_acquire);
        const size_type available = (consumer_.cached_head - tail) & MASK;
        
        const size_type count = (max_count < available) ? max_count : available;
        if (count == 0) return 0;
        
        const size_type first_chunk = ((Capacity - tail) < count) ? (Capacity - tail) : count;
        
        if constexpr (std::is_trivially_copyable_v<T>) {
            std::memcpy(data, &buffer_[tail], first_chunk * sizeof(T));
            if (count > first_chunk) {
                std::memcpy(data + first_chunk, &buffer_[0], (count - first_chunk) * sizeof(T));
            }
        } else {
            for (size_type i = 0; i < count; ++i) {
                data[i] = std::move(buffer_[(tail + i) & MASK]);
            }
        }
        
        consumer_.tail.store((tail + count) & MASK, std::memory_order_release);
        return count;
    }
    
    // ========================================================================
    // UTILITY FUNCTIONS
    // ========================================================================
    
    /**
     * @brief Approximate size (may be slightly stale)
     */
    [[nodiscard]] BLAZE_FORCEINLINE size_type size_approx() const noexcept {
        const size_type head = producer_.head.load(std::memory_order_relaxed);
        const size_type tail = consumer_.tail.load(std::memory_order_relaxed);
        return (head - tail) & MASK;
    }
    
    /**
     * @brief Check if empty (approximate)
     */
    [[nodiscard]] BLAZE_FORCEINLINE bool empty_approx() const noexcept {
        return producer_.head.load(std::memory_order_relaxed) == 
               consumer_.tail.load(std::memory_order_relaxed);
    }
    
    /**
     * @brief Check if full (approximate)
     */
    [[nodiscard]] BLAZE_FORCEINLINE bool full_approx() const noexcept {
        const size_type head = producer_.head.load(std::memory_order_relaxed);
        const size_type tail = consumer_.tail.load(std::memory_order_relaxed);
        return ((head + 1) & MASK) == tail;
    }
    
    /**
     * @brief Maximum capacity (one slot always empty)
     */
    [[nodiscard]] static constexpr size_type max_capacity() noexcept {
        return Capacity - 1;
    }
    
    /**
     * @brief Reset buffer (NOT thread-safe)
     */
    void reset() noexcept {
        producer_.head.store(0, std::memory_order_relaxed);
        producer_.cached_tail = 0;
        consumer_.tail.store(0, std::memory_order_relaxed);
        consumer_.cached_head = 0;
    }
};

// ============================================================================
// TYPE ALIASES
// ============================================================================

template<std::size_t N = 65536>
using FastTickBuffer = SPSCRingBufferOptimized<int64_t, N>;

template<std::size_t N = 8192>
using FastOrderBuffer = SPSCRingBufferOptimized<int64_t, N>;

} // namespace core
} // namespace blaze

#endif // BLAZE_CORE_SPSC_OPTIMIZED_HPP
