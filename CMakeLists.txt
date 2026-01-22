cmake_minimum_required(VERSION 3.20)
project(ml_cut LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(n88util CONFIG REQUIRED)
find_package(Boost CONFIG REQUIRED COMPONENTS filesystem system)
find_package(AimIO CONFIG REQUIRED)

add_executable(ml_cut src/main.cpp)
target_link_libraries(ml_cut PRIVATE AimIO::AimIO)

target_include_directories(ml_cut PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_include_directories(ml_cut PRIVATE
    $ENV{CONDA_PREFIX}/include
    $ENV{CONDA_PREFIX}/Library/include
)