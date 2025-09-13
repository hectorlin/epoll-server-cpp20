cmake_minimum_required(VERSION 3.20)
project(EpollServer)

# Set C++20 standard
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Add compiler flags
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -O2")

# High-frequency optimizations
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -march=native -mtune=native -flto -ffast-math -funroll-loops")
set(CMAKE_CXX_FLAGS_DEBUG "-O0 -g -DDEBUG")

# Set release as default
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Create the epoll server executable
add_executable(epoll_server epoll_server.cpp)

# Create a simple test client
add_executable(test_client test_client.cpp)

# Create latency test client
add_executable(latency_test_client latency_test_client.cpp)

# Create high-frequency socket server
add_executable(hf_socket_server hf_socket_server.cpp)

# Create high-frequency test client
add_executable(hf_test_client hf_test_client.cpp)

# Link required libraries
target_link_libraries(epoll_server)
target_link_libraries(test_client)
target_link_libraries(latency_test_client)
target_link_libraries(hf_socket_server)
target_link_libraries(hf_test_client)

# Set output directory
set_target_properties(epoll_server PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)

set_target_properties(test_client PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)

set_target_properties(latency_test_client PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)

set_target_properties(hf_socket_server PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)

set_target_properties(hf_test_client PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)
