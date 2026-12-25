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
    add_subdirectory(third_party/preloader-android)
    add_library(ambientsounds SHARED
        src/as6/EngineConditions.cpp
        src/as6/Engine.cpp
        src/as6/Bedrock.cpp
        src/as6/Audio.cpp
        src/as6/Runtime.cpp)
    target_include_directories(ambientsounds PRIVATE src third_party/preloader-android/src)
    target_compile_options(ambientsounds PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden)
    find_library(AS6_LOG_LIB log REQUIRED)
    target_link_libraries(ambientsounds PRIVATE preloader nlohmann_json::nlohmann_json ${AS6_LOG_LIB})
endif()
