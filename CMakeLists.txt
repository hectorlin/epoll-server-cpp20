cmake_minimum_required(VERSION 3.20)
project(EpollServer)

# Set C++20 standard
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Add compiler flags
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -O2")

# Create the epoll server executable
add_executable(epoll_server epoll_server.cpp)

# Create a simple test client
add_executable(test_client test_client.cpp)

# Create latency test client
add_executable(latency_test_client latency_test_client.cpp)

# Link required libraries
target_link_libraries(epoll_server)
target_link_libraries(test_client)
target_link_libraries(latency_test_client)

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
