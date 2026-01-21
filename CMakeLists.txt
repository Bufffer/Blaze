cmake_minimum_required(VERSION 3.16)
project(blaze VERSION 1.0.0 LANGUAGES CXX)

# ============================================================================
# BLAZE HFT FRAMEWORK - Build Configuration
# ============================================================================

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")
message(STATUS "Compiler: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")

# ============================================================================
# COMPILER FLAGS - MAXIMUM PERFORMANCE
# ============================================================================

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    # GCC/Clang flags
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -Wpedantic")
    set(CMAKE_CXX_FLAGS_RELEASE "-O3 -DNDEBUG -march=native -mtune=native -flto")
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -fno-rtti -fno-exceptions")
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -funroll-loops -fomit-frame-pointer")
    set(CMAKE_CXX_FLAGS_DEBUG "-O0 -g3 -fsanitize=address,undefined")
    
elseif(CMAKE_CXX_COMPILER_ID MATCHES "MSVC")
    # MSVC flags
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /W4 /permissive-")
    set(CMAKE_CXX_FLAGS_RELEASE "/O2 /Ob3 /DNDEBUG /GL /arch:AVX2")
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} /GR- /EHsc")
    set(CMAKE_CXX_FLAGS_DEBUG "/Od /Zi /RTC1")
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE "/LTCG")
endif()

# ============================================================================
# LIBRARY DEFINITION
# ============================================================================

add_library(blaze INTERFACE)
target_include_directories(blaze INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

# ============================================================================
# BENCHMARKS
# ============================================================================

option(BLAZE_BUILD_BENCHMARKS "Build benchmark suite" ON)

if(BLAZE_BUILD_BENCHMARKS)
    # Simple benchmark
    add_executable(blaze_benchmark benchmarks/benchmark_main.cpp)
    target_link_libraries(blaze_benchmark PRIVATE blaze)
    
    # Comprehensive benchmark suite
    add_executable(blaze_benchmark_suite benchmarks/benchmark_suite.cpp)
    target_link_libraries(blaze_benchmark_suite PRIVATE blaze)
    
    # Ultra-low latency comparison benchmark
    add_executable(blaze_ultra_benchmark benchmarks/ultra_benchmark.cpp)
    target_link_libraries(blaze_ultra_benchmark PRIVATE blaze)
    
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_link_libraries(blaze_benchmark PRIVATE pthread)
        target_link_libraries(blaze_benchmark_suite PRIVATE pthread)
        target_link_libraries(blaze_ultra_benchmark PRIVATE pthread)
    endif()
endif()

# ============================================================================
# TESTS
# ============================================================================

option(BLAZE_BUILD_TESTS "Build tests" ON)

if(BLAZE_BUILD_TESTS)
    enable_testing()
    
    # Unit tests
    add_executable(blaze_tests tests/test_main.cpp)
    target_link_libraries(blaze_tests PRIVATE blaze)
    
    # Stress tests
    add_executable(blaze_stress_tests tests/stress_tests.cpp)
    target_link_libraries(blaze_stress_tests PRIVATE blaze)
    
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_link_libraries(blaze_tests PRIVATE pthread)
        target_link_libraries(blaze_stress_tests PRIVATE pthread)
    endif()
    
    add_test(NAME blaze_tests COMMAND blaze_tests)
    add_test(NAME blaze_stress_tests COMMAND blaze_stress_tests)
endif()

# ============================================================================
# EXAMPLES
# ============================================================================

option(BLAZE_BUILD_EXAMPLES "Build examples" ON)

if(BLAZE_BUILD_EXAMPLES)
    add_executable(blaze_example examples/example_usage.cpp)
    target_link_libraries(blaze_example PRIVATE blaze)
    
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_link_libraries(blaze_example PRIVATE pthread)
    endif()
endif()

# ============================================================================
# INSTALLATION
# ============================================================================

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

install(TARGETS blaze
    EXPORT blazeTargets
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

install(EXPORT blazeTargets
    FILE blazeTargets.cmake
    NAMESPACE blaze::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/blaze
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/blazeConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/blazeConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/blazeConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/blaze
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/blazeConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/blazeConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/blaze
)

# ============================================================================
# SUMMARY
# ============================================================================

message(STATUS "")
message(STATUS "=== BLAZE HFT FRAMEWORK ${PROJECT_VERSION} ===")
message(STATUS "  Build benchmarks: ${BLAZE_BUILD_BENCHMARKS}")
message(STATUS "  Build tests:      ${BLAZE_BUILD_TESTS}")
message(STATUS "")
