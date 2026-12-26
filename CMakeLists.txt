cmake_minimum_required(VERSION 3.20)
project(CivSeedCPP VERSION 0.9.0 LANGUAGES CXX)

set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
    if(MINGW)
        add_link_options(-static)
    endif()
endif()

find_package(Threads REQUIRED)
add_library(civseed STATIC src/batch.cpp src/fractal.cpp src/ridges.cpp src/lakes.cpp src/scan.cpp src/players.cpp
    src/terrain.cpp src/maps.cpp src/continents.cpp src/rivers.cpp src/features.cpp src/wonders.cpp
    src/resources.cpp src/starts.cpp src/regions.cpp src/region_filter.cpp)
target_include_directories(civseed PUBLIC include)
option(CIVSEED_AVX2 "Build the runtime-dispatched x64 AVX2 kernels" ON)
if(CIVSEED_AVX2 AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64|x64)$"
   AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_OSX_ARCHITECTURES MATCHES "arm64"
   AND NOT CMAKE_GENERATOR_PLATFORM MATCHES "ARM" AND (MSVC OR CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"))
    target_sources(civseed PRIVATE src/ridges_avx2.cpp src/map_avx2.cpp)
    target_compile_definitions(civseed PRIVATE CIVSEED_HAS_AVX2)
    # Keep dispatch and the scalar path safe on older CPUs.
    if(MSVC)
        set_source_files_properties(src/ridges_avx2.cpp src/map_avx2.cpp PROPERTIES COMPILE_OPTIONS /arch:AVX2)
    else()
        set_source_files_properties(src/ridges_avx2.cpp src/map_avx2.cpp PROPERTIES COMPILE_OPTIONS -mavx2)
    endif()
endif()
option(CIVSEED_D3D11 "Enable Windows DirectCompute batch backend" ${WIN32})
if(CIVSEED_D3D11)
    if(NOT WIN32)
        message(FATAL_ERROR "DirectCompute requires Windows")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/ridges.hlsl)
    file(READ src/ridges.hlsl RIDGE_SHADER)
    configure_file(src/shader.hpp.in shader.hpp @ONLY)
    target_sources(civseed PRIVATE src/d3d11.cpp)
    if(NOT CMAKE_CROSSCOMPILING)
        add_executable(compile_lakes tools/compile_lakes.cpp)
        target_compile_features(compile_lakes PRIVATE cxx_std_20)
        if(MINGW)
            target_link_libraries(compile_lakes PRIVATE d3dcompiler_47)
        else()
            target_link_libraries(compile_lakes PRIVATE d3dcompiler)
        endif()
        add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/lakes_dxbc.hpp"
            COMMAND compile_lakes "${CMAKE_CURRENT_SOURCE_DIR}/src/lakes.hlsl"
                    "${CMAKE_CURRENT_BINARY_DIR}/lakes_dxbc.hpp"
            DEPENDS compile_lakes src/lakes.hlsl VERBATIM)
        add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/post_dxbc.hpp"
            COMMAND compile_lakes "${CMAKE_CURRENT_SOURCE_DIR}/src/post.hlsl"
                    "${CMAKE_CURRENT_BINARY_DIR}/post_dxbc.hpp" riverStage wonderStage featureStage placementStage
            DEPENDS compile_lakes src/post.hlsl VERBATIM)
        add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/continents_dxbc.hpp"
            COMMAND compile_lakes "${CMAKE_CURRENT_SOURCE_DIR}/src/continents.hlsl"
                    "${CMAKE_CURRENT_BINARY_DIR}/continents_dxbc.hpp" indexStage continentStage volcanoStage
            DEPENDS compile_lakes src/continents.hlsl VERBATIM)
        target_sources(civseed PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/lakes_dxbc.hpp"
            "${CMAKE_CURRENT_BINARY_DIR}/continents_dxbc.hpp"
            "${CMAKE_CURRENT_BINARY_DIR}/post_dxbc.hpp")
        target_compile_definitions(civseed PRIVATE CIVSEED_TERRAIN_GPU)
    endif()
    target_include_directories(civseed PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(civseed PRIVATE CIVSEED_D3D11)
    if(MINGW)
        target_link_libraries(civseed PRIVATE d3d11 dxgi d3dcompiler_47)
    else()
        target_link_libraries(civseed PRIVATE d3d11 dxgi d3dcompiler)
    endif()
endif()
target_compile_features(civseed PUBLIC cxx_std_20)
target_link_libraries(civseed PUBLIC Threads::Threads)
add_executable(civseed_cli src/main.cpp)
target_link_libraries(civseed_cli PRIVATE civseed)
target_compile_definitions(civseed_cli PRIVATE CIVSEED_VERSION="${PROJECT_VERSION}")
set_target_properties(civseed_cli PROPERTIES OUTPUT_NAME civseed)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
