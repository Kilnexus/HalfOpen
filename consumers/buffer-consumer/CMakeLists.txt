cmake_minimum_required(VERSION 3.16)
project(HalfOpenConsumer LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(HalfOpen 0.1.1 EXACT CONFIG REQUIRED)

add_executable(buffer_consumer main.c)
target_link_libraries(buffer_consumer PRIVATE HalfOpen::HalfOpen)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(buffer_consumer PRIVATE
        -Wall -Wextra -Wpedantic -Werror -pedantic-errors)
endif()

include(CTest)
add_test(NAME consumer.halfopen COMMAND buffer_consumer)
