cmake_minimum_required(VERSION 3.16)
project(OrderBook CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Release build gets full optimizations
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_FLAGS_RELEASE "-O3 -march=native -DNDEBUG")
set(CMAKE_CXX_FLAGS_DEBUG   "-g -O0 -fsanitize=address,undefined")

add_executable(orderbook
    src/main.cpp
    src/OrderBook.cpp
)

target_include_directories(orderbook PRIVATE include)
target_compile_options(orderbook PRIVATE -Wall -Wextra -Wpedantic)

# Link pthreads for shared_mutex
find_package(Threads REQUIRED)
target_link_libraries(orderbook PRIVATE Threads::Threads)
