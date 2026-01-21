/*
 * BLAZE HFT FRAMEWORK - Memory Pool
 * Zero-Allocation Memory Management
 * Copyright (c) 2026 Blaze Trading Systems
 */

#ifndef BLAZE_CORE_MEMORY_POOL_HPP
#define BLAZE_CORE_MEMORY_POOL_HPP

#pragma once

#include <atomic>
#include <cstddef>
#include <array>
#include <cassert>
#include "ring_buffer.hpp"

namespace blaze {
namespace core {

/**
 * @brief Lock-free fixed-size object pool
 * O(1) alloc/free, zero allocations in hot path
 */
template<typename T, std::size_t PoolSize>
class FixedPool {
    static_assert(PoolSize > 0 && is_power_of_2(PoolSize));

    struct alignas(BLAZE_CACHE_LINE_SIZE) Block {
        union { T object; Block* next; };
        std::atomic<bool> in_use{false};
        Block() noexcept : next{nullptr} {}
    };

    std::array<Block, PoolSize> blocks_;
    alignas(BLAZE_CACHE_LINE_SIZE) std::atomic<Block*> free_list_{nullptr};
    alignas(BLAZE_CACHE_LINE_SIZE) std::atomic<size_t> allocated_{0};
    std::atomic<uint64_t> total_allocs_{0}, failed_allocs_{0};

public:
    FixedPool() noexcept {
        for (size_t i = 0; i < PoolSize - 1; ++i) blocks_[i].next = &blocks_[i + 1];
        blocks_[PoolSize - 1].next = nullptr;
        free_list_.store(&blocks_[0], std::memory_order_relaxed);
    }

    [[nodiscard]] BLAZE_FORCEINLINE T* allocate() noexcept {
        Block* block = free_list_.load(std::memory_order_acquire);
        while (block && !free_list_.compare_exchange_weak(block, block->next,
            std::memory_order_release, std::memory_order_acquire));
        if (!block) { failed_allocs_.fetch_add(1, std::memory_order_relaxed); return nullptr; }
        block->in_use.store(true, std::memory_order_relaxed);
        allocated_.fetch_add(1, std::memory_order_relaxed);
        total_allocs_.fetch_add(1, std::memory_order_relaxed);
        return &block->object;
    }

    template<typename... Args>
    [[nodiscard]] BLAZE_FORCEINLINE T* create(Args&&... args) noexcept {
        T* p = allocate();
        return p ? new (p) T(std::forward<Args>(args)...) : nullptr;
    }

    BLAZE_FORCEINLINE void deallocate(T* ptr) noexcept {
        if (!ptr) return;
        Block* block = reinterpret_cast<Block*>(reinterpret_cast<char*>(ptr) - offsetof(Block, object));
        block->in_use.store(false, std::memory_order_relaxed);
        Block* head = free_list_.load(std::memory_order_relaxed);
        do { block->next = head; } while (!free_list_.compare_exchange_weak(head, block,
            std::memory_order_release, std::memory_order_relaxed));
        allocated_.fetch_sub(1, std::memory_order_relaxed);
    }

    void destroy(T* ptr) noexcept { if (ptr) { ptr->~T(); deallocate(ptr); } }
    [[nodiscard]] size_t allocated() const noexcept { return allocated_.load(std::memory_order_relaxed); }
    [[nodiscard]] size_t available() const noexcept { return PoolSize - allocated(); }
    [[nodiscard]] static constexpr size_t capacity() noexcept { return PoolSize; }
};

/**
 * @brief Fast arena allocator - sequential allocation, bulk reset
 */
template<std::size_t Size>
class Arena {
    alignas(BLAZE_CACHE_LINE_SIZE) std::array<char, Size> buffer_;
    std::size_t offset_{0};

public:
    [[nodiscard]] BLAZE_FORCEINLINE void* allocate(size_t size, size_t align = alignof(std::max_align_t)) noexcept {
        size_t aligned = (offset_ + align - 1) & ~(align - 1);
        if (aligned + size > Size) return nullptr;
        void* p = buffer_.data() + aligned;
        offset_ = aligned + size;
        return p;
    }

    template<typename T, typename... Args>
    [[nodiscard]] T* create(Args&&... args) noexcept {
        void* p = allocate(sizeof(T), alignof(T));
        return p ? new (p) T(std::forward<Args>(args)...) : nullptr;
    }

    void reset() noexcept { offset_ = 0; }
    [[nodiscard]] size_t used() const noexcept { return offset_; }
    [[nodiscard]] size_t available() const noexcept { return Size - offset_; }
    [[nodiscard]] static constexpr size_t capacity() noexcept { return Size; }
};

template<typename T> using SmallPool = FixedPool<T, 1024>;
template<typename T> using MediumPool = FixedPool<T, 8192>;
template<typename T> using LargePool = FixedPool<T, 65536>;
using SmallArena = Arena<65536>;
using MediumArena = Arena<1048576>;

} // namespace core
} // namespace blaze

#endif
