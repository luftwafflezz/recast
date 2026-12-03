cmake_minimum_required(VERSION 3.21)

project(Recast
    VERSION 0.1.0
    DESCRIPTION "A Qt front end for FFmpeg"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets)
qt_standard_project_setup()

option(RECAST_BUILD_TESTS "Build the test suite" ON)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra)
elseif(MSVC)
    # The sources are UTF-8 ("…", "×"); without /utf-8 MSVC reads them in the
    # system code page.
    add_compile_options(/W3 /utf-8)
endif()

include(GNUInstallDirs)
add_subdirectory(src)

if(RECAST_BUILD_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    enable_testing()
    add_subdirectory(tests)
endif()
