# Epoll Server (C++20) - High Performance TCP Server

A high-performance, production-ready epoll-based TCP server implemented in C++20 with comprehensive testing and benchmarking tools.

## 🚀 Features

- **Epoll-based I/O multiplexing**: Efficient handling of thousands of concurrent connections
- **Non-blocking I/O**: All sockets operate in non-blocking mode for maximum performance
- **Echo server**: Responds to client messages with an echo for testing
- **Modern C++20**: Uses `std::format`, RAII, and other modern C++ features
- **Cross-platform**: Works on Linux systems with epoll support
- **Comprehensive testing**: Includes interactive client and latency benchmarking tools
- **High performance**: Achieves 25,000+ requests/second with sub-20μs average latency

## 📁 Project Structure

```
wilson/
├── epoll_server.cpp          # Main epoll server implementation
├── test_client.cpp           # Interactive test client
├── latency_test_client.cpp   # Performance benchmarking client
├── CMakeLists.txt           # Build configuration
└── README.md                # This file
```

## 🛠️ Building

### Prerequisites

- CMake 3.20 or higher
- C++20 compatible compiler (GCC 10+, Clang 12+)
- Linux system with epoll support

### Build Instructions

```bash
# Create build directory
mkdir build
cd build

# Configure with CMake
cmake ..

# Build the project
make

# Or build with multiple cores
make -j$(nproc)
```

The executables will be created in the `build/bin/` directory:
- `epoll_server`: The main server executable
- `test_client`: Interactive test client
- `latency_test_client`: Performance benchmarking client

## 🎯 Usage

### Running the Server

```bash
# Run on default port 8080
./bin/epoll_server

# Run on custom port
./bin/epoll_server 9000
```

### Interactive Testing

```bash
# Connect to localhost on default port 8080
./bin/test_client

# Connect to specific host and port
./bin/test_client 127.0.0.1 9000
```

### Performance Benchmarking

```bash
# Basic latency test (1000 requests)
./bin/latency_test_client

# Custom latency test
./bin/latency_test_client --num-tests 5000 --message "performance_test"

# Throughput test (10 seconds)
./bin/latency_test_client --throughput --duration 10

# Custom host and port
./bin/latency_test_client --host 192.168.1.100 --port 8080 --num-tests 1000
```

### Command Line Options for Latency Test Client

```bash
Usage: latency_test_client [options]
Options:
  -h, --host HOST     Server host (default: 127.0.0.1)
  -p, --port PORT     Server port (default: 8080)
  -n, --num-tests N   Number of latency tests (default: 1000)
  -d, --duration S    Throughput test duration in seconds (default: 10)
  -m, --message MSG   Test message (default: latency_test)
  -t, --throughput    Run throughput test instead of latency test
  --help              Show this help message
```

## 📊 Performance Results

### Latency Test Results (1000 requests)
```
=== Latency Test Results ===
Successful tests: 1000
Failed tests: 0
Success rate: 100.00%

Latency Statistics (microseconds):
  Minimum:      6.00 μs
  Average:     14.08 μs
  Maximum:    150.00 μs

Percentiles (microseconds):
  50th:        11.00 μs
  90th:        20.00 μs
  95th:        34.00 μs
  99th:        70.00 μs
  99.9th:      70.00 μs
```

### Throughput Test Results (5 seconds)
```
=== Latency Test Results ===
Successful tests: 127,023
Failed tests: 0
Success rate: 100.00%

Latency Statistics (microseconds):
  Minimum:      2.00 μs
  Average:     38.76 μs
  Maximum:  88351.00 μs

Percentiles (microseconds):
  50th:        23.00 μs
  90th:        31.00 μs
  95th:        37.00 μs
  99th:        87.00 μs
  99.9th:     331.00 μs

Throughput: 25,390.45 requests/second
```

## 🏗️ Architecture

### EpollServer Class

The main server class handles:
- Socket creation and binding with SO_REUSEADDR
- Epoll instance management and event monitoring
- Event loop processing with efficient I/O multiplexing
- Client connection handling and cleanup
- Message echoing with proper error handling

### Key Components

1. **Server Socket**: Listens for incoming connections on specified port
2. **Epoll Instance**: Monitors file descriptors for events (O(1) complexity)
3. **Event Loop**: Processes epoll events and handles I/O operations
4. **Client Management**: Tracks and manages client connections efficiently
5. **Non-blocking I/O**: All operations use non-blocking sockets

### Event Handling

- `EPOLLIN`: Data available for reading
- `EPOLLHUP`: Client disconnected gracefully
- `EPOLLERR`: Error occurred on socket

### Latency Test Client Features

- **Precise Timing**: Uses `std::chrono::high_resolution_clock` for microsecond precision
- **Statistical Analysis**: Calculates min, max, average, and percentiles
- **Two Test Modes**: 
  - Latency test: Fixed number of requests
  - Throughput test: Fixed duration with maximum requests
- **Command Line Interface**: Flexible configuration options
- **Real-time Progress**: Shows test progress for long-running tests

## 🔧 Technical Details

### Memory Management
- RAII principles for automatic resource cleanup
- Efficient buffer management with fixed-size buffers
- Minimal memory allocation during runtime

### Error Handling
- Comprehensive error checking for all system calls
- Graceful handling of connection failures
- Proper cleanup on errors and shutdown

### Performance Optimizations
- Non-blocking I/O for all sockets
- Epoll for O(1) event notification
- Efficient buffer management
- Minimal system call overhead

## 📈 Performance Characteristics

- **Scalable**: Can handle thousands of concurrent connections
- **Efficient**: Uses epoll for O(1) event notification
- **Non-blocking**: No threads blocked on I/O operations
- **Memory efficient**: Minimal memory overhead per connection
- **High throughput**: 25,000+ requests per second
- **Low latency**: Sub-20μs average response time

## 🧪 Testing

### Test Clients

1. **Interactive Client** (`test_client`):
   - Manual testing and debugging
   - Real-time message exchange
   - Connection management

2. **Latency Test Client** (`latency_test_client`):
   - Automated performance testing
   - Statistical analysis
   - Throughput measurement
   - Configurable test parameters

### Example Test Session

```bash
# Terminal 1: Start server
./bin/epoll_server

# Terminal 2: Run latency test
./bin/latency_test_client --num-tests 1000

# Terminal 3: Interactive testing
./bin/test_client
```

## 🔍 Example Output

### Server Output
```
Server initialized on port 8080
Epoll server started. Waiting for connections...
New client connected: 127.0.0.1:45678
Received from client 4: Hello, Server!
Client 4 disconnected
```

### Interactive Client Output
```
Connected to server 127.0.0.1:8080

Test client started. Type messages to send to server (type 'quit' to exit):
Hello, Server!
Sent: Hello, Server!
Server response: Echo: Hello, Server!
quit
Disconnected from server
```

### Latency Test Output
```
Connected to server 127.0.0.1:8080
Running 1000 latency tests...
Test message: "latency_test"

Completed 1000/1000 tests

=== Latency Test Results ===
Successful tests: 1000
Failed tests: 0
Success rate: 100.00%

Latency Statistics (microseconds):
  Minimum:      6.00 μs
  Average:     14.08 μs
  Maximum:    150.00 μs

Percentiles (microseconds):
  50th:        11.00 μs
  90th:        20.00 μs
  95th:        34.00 μs
  99th:        70.00 μs
  99.9th:      70.00 μs
```

## 🚀 Getting Started

1. **Clone and build**:
   ```bash
   git clone <repository>
   cd wilson
   mkdir build && cd build
   cmake .. && make
   ```

2. **Start the server**:
   ```bash
   ./bin/epoll_server
   ```

3. **Test the server**:
   ```bash
   # In another terminal
   ./bin/test_client
   ```

4. **Run performance tests**:
   ```bash
   # In another terminal
   ./bin/latency_test_client --num-tests 1000
   ```

## 📝 License

This project is provided as-is for educational and development purposes.

## 🤝 Contributing

Contributions are welcome! Please feel free to submit issues, feature requests, or pull requests.

---

**Built with ❤️ using C++20 and modern system programming techniques**