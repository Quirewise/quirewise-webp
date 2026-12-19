cmake_minimum_required(VERSION 3.21)
project(QuirewiseWebpConsumer C)

find_package(QuirewiseWebp 1.0 CONFIG REQUIRED)

add_executable(consumer main.c)
target_compile_features(consumer PRIVATE c_std_11)
target_link_libraries(consumer PRIVATE Quirewise::Webp)
