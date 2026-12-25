cmake_minimum_required(VERSION 3.22)
project(AmbientSounds6Bedrock VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(AS6_BUILD_TESTS "Build host-side engine tests" ${PROJECT_IS_TOP_LEVEL})

if(AS6_BUILD_TESTS AND NOT ANDROID)
    include(FetchContent)
    FetchContent_Declare(nlohmann_json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG v3.11.3)
    FetchContent_MakeAvailable(nlohmann_json)
    add_executable(as6_engine_test tests/EngineTest.cpp src/as6/EngineConditions.cpp src/as6/Engine.cpp)
    target_include_directories(as6_engine_test PRIVATE src)
    target_link_libraries(as6_engine_test PRIVATE nlohmann_json::nlohmann_json)
    enable_testing()
    add_test(NAME engine_asset_load COMMAND as6_engine_test ${CMAKE_SOURCE_DIR}/assets/ambientsounds)
endif()

if(ANDROID)
    include(FetchContent)
    if(NOT TARGET preloader)
        FetchContent_Declare(
            preloader
            GIT_REPOSITORY https://github.com/LiteLDev/preloader-android.git
            GIT_TAG main
        )
        FetchContent_MakeAvailable(preloader)
    endif()

    add_library(ambientsounds SHARED
        src/main.cpp
        src/as6/EngineConditions.cpp
        src/as6/Engine.cpp
        src/as6/Bedrock.cpp
        src/as6/Audio.cpp
        src/as6/Runtime.cpp)
    set_target_properties(ambientsounds PROPERTIES OUTPUT_NAME "ambientsounds")
    target_include_directories(ambientsounds PRIVATE src)
    find_library(AS6_LOG_LIB log REQUIRED)
    find_library(AS6_ANDROID_LIB android REQUIRED)
    target_link_libraries(ambientsounds PRIVATE
        preloader
        nlohmann_json::nlohmann_json
        fmt::fmt
        ${AS6_LOG_LIB}
        ${AS6_ANDROID_LIB}
        dl)
    target_compile_options(ambientsounds PRIVATE
        -Wall
        -Wextra
        -Wno-missing-field-initializers
        -ffunction-sections
        -fdata-sections
        -fvisibility=hidden
        -fvisibility-inlines-hidden
        -fno-rtti)
    target_link_options(ambientsounds PRIVATE
        -Wl,--gc-sections
        -Wl,--hash-style=gnu
        -Wl,-z,max-page-size=16384)

    if(CMAKE_BUILD_TYPE STREQUAL "Release" AND CMAKE_STRIP)
        add_custom_command(TARGET ambientsounds POST_BUILD
            COMMAND "${CMAKE_STRIP}" --strip-unneeded "$<TARGET_FILE:ambientsounds>"
            COMMENT "Stripping libambientsounds.so")
    endif()

    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(AS6_LEVIPACK_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ambientsounds.levipack")
    add_custom_command(TARGET ambientsounds POST_BUILD
        COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/package_mod.py"
            --library "$<TARGET_FILE:ambientsounds>"
            --assets-dir "${CMAKE_CURRENT_SOURCE_DIR}/assets"
            --version-header "${CMAKE_CURRENT_SOURCE_DIR}/src/as6/Version.hpp"
            --output "${AS6_LEVIPACK_OUTPUT}"
        BYPRODUCTS "${AS6_LEVIPACK_OUTPUT}"
        COMMENT "Packaging ambientsounds.levipack")
endif()
