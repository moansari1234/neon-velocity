cmake_minimum_required(VERSION 3.22.1)
project(NeonVelocityTests LANGUAGES C CXX)

include(FetchContent)
include(CTest)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Reuse the platform-independent core C++20 target from app/src/main/cpp
add_subdirectory(
    ${CMAKE_CURRENT_SOURCE_DIR}/../../main/cpp
    ${CMAKE_CURRENT_BINARY_DIR}/neonvelocity_cpp
)

FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.8.0
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(Catch2)

add_executable(neonvelocity_tests
    test_phase1.cpp
    test_audio_dsp.cpp
    test_gameplay_phase3.cpp
    test_phase4.cpp
    test_progression.cpp
    test_live_beat.cpp
)

target_link_libraries(neonvelocity_tests
    PRIVATE
        neonvelocity_core
        Catch2::Catch2WithMain
)

if(MSVC)
    target_compile_options(neonvelocity_tests PRIVATE /W4)
else()
    target_compile_options(neonvelocity_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(WIN32)
    add_test(NAME neonvelocity_tests COMMAND neonvelocity_tests)
else()
    list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
    include(Catch)
    catch_discover_tests(neonvelocity_tests)
endif()
