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
        -Wall -Wextra
        -fvisibility=hidden -fvisibility-inlines-hidden
        -ffunction-sections -fdata-sections)
    target_link_options(ambientsounds PRIVATE
        -Wl,--gc-sections
        -Wl,--hash-style=gnu
        -Wl,-z,max-page-size=16384)
endif()
