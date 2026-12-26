cmake_minimum_required(VERSION 3.20)
project(CivSeedCPP VERSION 0.6.1 LANGUAGES CXX)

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
add_library(civseed STATIC src/fractal.cpp src/ridges.cpp src/lakes.cpp src/scan.cpp src/players.cpp
    src/terrain.cpp src/continents.cpp src/rivers.cpp src/features.cpp src/wonders.cpp
    src/resources.cpp src/starts.cpp src/regions.cpp)
target_include_directories(civseed PUBLIC include)
target_compile_features(civseed PUBLIC cxx_std_20)
target_link_libraries(civseed PUBLIC Threads::Threads)
add_executable(civseed_cli src/main.cpp)
target_link_libraries(civseed_cli PRIVATE civseed)
set_target_properties(civseed_cli PROPERTIES OUTPUT_NAME civseed)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
