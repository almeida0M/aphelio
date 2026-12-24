cmake_minimum_required(VERSION 3.16)
project(aphelio LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Threads REQUIRED)

add_executable(aphelio
    src/main.cpp
    src/render/framebuffer.cpp
    src/render/input.cpp
    src/render/terminal.cpp
)

target_include_directories(aphelio PRIVATE include)
target_link_libraries(aphelio PRIVATE Threads::Threads)

if(MSVC)
    target_compile_options(aphelio PRIVATE /W4 /O2)
else()
    target_compile_options(aphelio PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(aphelio PRIVATE $<$<CONFIG:Release>:-O3>)
endif()
