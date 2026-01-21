/*
 * BLAZE HFT FRAMEWORK
 * Main include header
 * Copyright (c) 2026 Blaze Trading Systems
 */

#ifndef BLAZE_HPP
#define BLAZE_HPP

#pragma once

#include "blaze/core/ring_buffer.hpp"
#include "blaze/core/spsc_optimized.hpp"  // Ultra-low latency SPSC v2
#include "blaze/core/spsc_ultra.hpp"      // Ultra-fast SPSC v3 (sub-3ns target)
#include "blaze/core/memory_pool.hpp"
#include "blaze/core/timer.hpp"

namespace blaze {

// Version info
constexpr int VERSION_MAJOR = 1;
constexpr int VERSION_MINOR = 0;
constexpr int VERSION_PATCH = 0;
constexpr const char* VERSION_STRING = "1.0.0";

} // namespace blaze

#endif // BLAZE_HPP
