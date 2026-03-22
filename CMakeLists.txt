cmake_minimum_required(VERSION 3.16)
project(cpptop LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_compile_options(-Wall -Wextra -Wpedantic)

# Find ncurses (the library that draws the terminal UI)
find_package(Curses REQUIRED)

add_executable(cpptop main.cpp)

target_include_directories(cpptop PRIVATE ${CURSES_INCLUDE_DIRS})
target_link_libraries(cpptop PRIVATE
    ${CURSES_LIBRARIES}
    stdc++fs          # std::filesystem on GCC < 9
)