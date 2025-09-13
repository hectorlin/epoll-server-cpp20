#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <sys/epoll.h>
#include <fcntl.h>
#include <cstring>
#include <vector>
#include <memory>
#include <string>
#include <format>
#include <chrono>
#include <thread>
#include <atomic>
#include <array>
#include <span>
#include <bit>
#include <sched.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <signal.h>
#include <sys/uio.h>
#include <netinet/tcp.h>

// High-frequency trading inspired optimizations
class HighFrequencySocketServer {
private:
    // Core server components
    int server_fd;
    int epoll_fd;
    int port;
    std::atomic<bool> running{false};
    
    // Performance tuning constants
    static constexpr int MAX_EVENTS = 65536;  // Increased for high concurrency
    static constexpr int BUFFER_SIZE = 8192;  // Larger buffers for efficiency
    static constexpr int MAX_CONNECTIONS = 100000;
    static constexpr int MEMORY_POOL_SIZE = 1024 * 1024; // 1MB memory pool
    
    // Memory pool for zero-allocation performance
    struct MemoryPool {
        std::array<char, MEMORY_POOL_SIZE> pool;
        std::atomic<size_t> offset{0};
        
        char* allocate(size_t size) {
            size_t current_offset = offset.fetch_add(size, std::memory_order_relaxed);
            if (current_offset + size > MEMORY_POOL_SIZE) {
                return nullptr; // Pool exhausted
            }
            return pool.data() + current_offset;
        }
        
        void reset() {
            offset.store(0, std::memory_order_relaxed);
        }
    } memory_pool;
    
    // Connection tracking with cache-friendly layout
    struct Connection {
        int fd;
        std::array<char, BUFFER_SIZE> read_buffer;
        std::array<char, BUFFER_SIZE> write_buffer;
        size_t read_pos{0};
        size_t write_pos{0};
        std::chrono::steady_clock::time_point last_activity;
        bool is_active{true};
        
        Connection(int socket_fd) : fd(socket_fd), last_activity(std::chrono::steady_clock::now()) {}
    };
    
    // Use vector for better cache locality than map
    std::vector<std::unique_ptr<Connection>> connections;
    std::vector<int> free_connection_slots;
    
    // Performance counters
    std::atomic<uint64_t> total_requests{0};
    std::atomic<uint64_t> total_bytes_sent{0};
    std::atomic<uint64_t> total_bytes_received{0};
    std::atomic<uint64_t> connection_count{0};
    
    // CPU affinity
    int cpu_core{-1};
    
public:
    explicit HighFrequencySocketServer(int port, int cpu_core = -1) 
        : server_fd(-1), epoll_fd(-1), port(port), cpu_core(cpu_core) {
        
        // Pre-allocate connection slots
        connections.reserve(MAX_CONNECTIONS);
        free_connection_slots.reserve(MAX_CONNECTIONS);
        
        // Set CPU affinity if specified
        if (cpu_core >= 0) {
            set_cpu_affinity(cpu_core);
        }
        
        // Set process priority for real-time performance
        set_realtime_priority();
        
        // Lock memory to prevent swapping
        lock_memory();
    }
    
    ~HighFrequencySocketServer() {
        cleanup();
    }

    bool initialize() {
        // Create server socket with optimizations
        server_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (server_fd == -1) {
            std::cerr << "Failed to create socket: " << strerror(errno) << std::endl;
            return false;
        }

        // Set socket options for high performance
        int opt = 1;
        
        // Enable address reuse
        if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
            std::cerr << "Failed to set SO_REUSEADDR: " << strerror(errno) << std::endl;
            return false;
        }
        
        // Enable port reuse
        if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt)) == -1) {
            std::cerr << "Failed to set SO_REUSEPORT: " << strerror(errno) << std::endl;
            return false;
        }
        
        // Set TCP_NODELAY for low latency
        if (setsockopt(server_fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt)) == -1) {
            std::cerr << "Failed to set TCP_NODELAY: " << strerror(errno) << std::endl;
            return false;
        }
        
        // Set receive buffer size
        int rcvbuf = 1024 * 1024; // 1MB
        if (setsockopt(server_fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf)) == -1) {
            std::cerr << "Failed to set SO_RCVBUF: " << strerror(errno) << std::endl;
            return false;
        }
        
        // Set send buffer size
        int sndbuf = 1024 * 1024; // 1MB
        if (setsockopt(server_fd, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf)) == -1) {
            std::cerr << "Failed to set SO_SNDBUF: " << strerror(errno) << std::endl;
            return false;
        }

        // Set socket to non-blocking
        int flags = fcntl(server_fd, F_GETFL, 0);
        if (fcntl(server_fd, F_SETFL, flags | O_NONBLOCK) == -1) {
            std::cerr << "Failed to set socket to non-blocking: " << strerror(errno) << std::endl;
            return false;
        }

        // Bind socket
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = INADDR_ANY;
        address.sin_port = htons(port);

        if (bind(server_fd, (sockaddr*)&address, sizeof(address)) == -1) {
            std::cerr << "Failed to bind socket: " << strerror(errno) << std::endl;
            return false;
        }

        // Listen for connections with high backlog
        if (listen(server_fd, 65536) == -1) {
            std::cerr << "Failed to listen: " << strerror(errno) << std::endl;
            return false;
        }

        // Create epoll instance with EPOLL_CLOEXEC
        epoll_fd = epoll_create1(EPOLL_CLOEXEC);
        if (epoll_fd == -1) {
            std::cerr << "Failed to create epoll instance: " << strerror(errno) << std::endl;
            return false;
        }

        // Add server socket to epoll
        epoll_event event{};
        event.events = EPOLLIN | EPOLLET; // Edge-triggered for better performance
        event.data.fd = server_fd;
        if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, server_fd, &event) == -1) {
            std::cerr << "Failed to add server socket to epoll: " << strerror(errno) << std::endl;
            return false;
        }

        std::cout << std::format("High-frequency server initialized on port {} (CPU core: {})\n", 
                                port, cpu_core >= 0 ? std::to_string(cpu_core) : "any");
        return true;
    }

    void run() {
        if (!initialize()) {
            return;
        }

        running.store(true, std::memory_order_release);
        std::vector<epoll_event> events(MAX_EVENTS);
        
        std::cout << "High-frequency server started. Waiting for connections...\n";
        std::cout << "Performance optimizations: CPU affinity, memory locking, zero-copy I/O\n";

        // Performance monitoring thread
        std::thread stats_thread([this]() {
            while (running.load(std::memory_order_acquire)) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                print_stats();
            }
        });

        while (running.load(std::memory_order_acquire)) {
            int num_events = epoll_wait(epoll_fd, events.data(), MAX_EVENTS, 1000);
            
            if (num_events == -1) {
                if (errno == EINTR) {
                    continue; // Interrupted by signal, continue
                }
                std::cerr << "epoll_wait failed: " << strerror(errno) << std::endl;
                break;
            }

            // Process events in batches for better cache performance
            for (int i = 0; i < num_events; ++i) {
                int fd = events[i].data.fd;
                uint32_t event_mask = events[i].events;

                if (fd == server_fd) {
                    handle_new_connections();
                } else {
                    if (event_mask & EPOLLIN) {
                        handle_client_data(fd);
                    }
                    if (event_mask & (EPOLLHUP | EPOLLERR)) {
                        handle_client_disconnect(fd);
                    }
                }
            }
        }

        // Cleanup
        running.store(false, std::memory_order_release);
        if (stats_thread.joinable()) {
            stats_thread.join();
        }
    }

    void stop() {
        running.store(false, std::memory_order_release);
    }

private:
    void handle_new_connections() {
        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        
        // Accept multiple connections in a loop for efficiency
        while (true) {
            int client_fd = accept(server_fd, (sockaddr*)&client_addr, &client_len);
            if (client_fd == -1) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break; // No more connections to accept
                }
                std::cerr << "Failed to accept connection: " << strerror(errno) << std::endl;
                break;
            }

            // Optimize client socket
            optimize_socket(client_fd);

            // Add to connection pool
            add_connection(client_fd, client_addr);
        }
    }

    void add_connection(int client_fd, const sockaddr_in& /* client_addr */) {
        // Find free slot or create new connection
        int slot = -1;
        if (!free_connection_slots.empty()) {
            slot = free_connection_slots.back();
            free_connection_slots.pop_back();
        } else if (connections.size() < MAX_CONNECTIONS) {
            slot = connections.size();
            connections.emplace_back();
        } else {
            // Connection limit reached
            close(client_fd);
            return;
        }

        // Create connection object
        connections[slot] = std::make_unique<Connection>(client_fd);

        // Add to epoll with edge-triggered mode
        epoll_event event{};
        event.events = EPOLLIN | EPOLLET | EPOLLHUP | EPOLLERR;
        event.data.fd = client_fd;
        if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, client_fd, &event) == -1) {
            std::cerr << "Failed to add client socket to epoll: " << strerror(errno) << std::endl;
            close(client_fd);
            return;
        }

        connection_count.fetch_add(1, std::memory_order_relaxed);
        
        if (connection_count.load(std::memory_order_relaxed) % 1000 == 0) {
            std::cout << std::format("Active connections: {}\n", 
                                    connection_count.load(std::memory_order_relaxed));
        }
    }

    void handle_client_data(int client_fd) {
        // Find connection by fd (linear search for simplicity)
        Connection* conn = find_connection(client_fd);
        if (!conn) return;

        // Read data in a loop for edge-triggered epoll
        while (true) {
            ssize_t bytes_read = read(client_fd, conn->read_buffer.data() + conn->read_pos, 
                                    BUFFER_SIZE - conn->read_pos);
            
            if (bytes_read > 0) {
                conn->read_pos += bytes_read;
                total_bytes_received.fetch_add(bytes_read, std::memory_order_relaxed);
                
                // Process complete messages
                process_messages(conn);
                
                // Update activity time
                conn->last_activity = std::chrono::steady_clock::now();
            } else if (bytes_read == 0) {
                // Client closed connection
                handle_client_disconnect(client_fd);
                break;
            } else {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break; // No more data available
                }
                std::cerr << "Error reading from client " << client_fd << ": " << strerror(errno) << std::endl;
                handle_client_disconnect(client_fd);
                break;
            }
        }
    }

    void process_messages(Connection* conn) {
        // Simple message processing - echo back the data
        while (conn->read_pos > 0) {
            // Find message boundary (simple newline-based protocol)
            char* newline = static_cast<char*>(memchr(conn->read_buffer.data(), '\n', conn->read_pos));
            if (!newline) break; // Incomplete message
            
            size_t message_len = newline - conn->read_buffer.data() + 1;
            
            // Prepare response
            std::string response = std::format("HF_ECHO: {}\n", 
                std::string(conn->read_buffer.data(), message_len - 1));
            
            // Send response
            send_response(conn, response);
            
            // Move remaining data to front of buffer
            size_t remaining = conn->read_pos - message_len;
            if (remaining > 0) {
                memmove(conn->read_buffer.data(), 
                       conn->read_buffer.data() + message_len, remaining);
            }
            conn->read_pos = remaining;
            
            total_requests.fetch_add(1, std::memory_order_relaxed);
        }
    }

    void send_response(Connection* conn, const std::string& response) {
        // Use writev for efficient sending
        iovec iov;
        iov.iov_base = const_cast<char*>(response.data());
        iov.iov_len = response.length();
        
        ssize_t bytes_sent = writev(conn->fd, &iov, 1);
        if (bytes_sent > 0) {
            total_bytes_sent.fetch_add(bytes_sent, std::memory_order_relaxed);
        } else if (bytes_sent == -1 && errno != EAGAIN && errno != EWOULDBLOCK) {
            std::cerr << "Failed to send response: " << strerror(errno) << std::endl;
        }
    }

    void handle_client_disconnect(int client_fd) {
        // Find and remove connection
        for (size_t i = 0; i < connections.size(); ++i) {
            if (connections[i] && connections[i]->fd == client_fd) {
                // Remove from epoll
                epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, nullptr);
                
                // Close socket
                close(client_fd);
                
                // Mark slot as free
                connections[i].reset();
                free_connection_slots.push_back(i);
                
                connection_count.fetch_sub(1, std::memory_order_relaxed);
                break;
            }
        }
    }

    Connection* find_connection(int client_fd) {
        for (auto& conn : connections) {
            if (conn && conn->fd == client_fd) {
                return conn.get();
            }
        }
        return nullptr;
    }

    void optimize_socket(int fd) {
        // Set TCP_NODELAY for low latency
        int opt = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));
        
        // Set socket to non-blocking
        int flags = fcntl(fd, F_GETFL, 0);
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        
        // Set buffer sizes
        int rcvbuf = 64 * 1024; // 64KB
        int sndbuf = 64 * 1024; // 64KB
        setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
        setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
    }

    void set_cpu_affinity(int core) {
        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);
        CPU_SET(core, &cpuset);
        
        if (sched_setaffinity(0, sizeof(cpuset), &cpuset) == -1) {
            std::cerr << "Failed to set CPU affinity: " << strerror(errno) << std::endl;
        } else {
            std::cout << std::format("Set CPU affinity to core {}\n", core);
        }
    }

    void set_realtime_priority() {
        struct sched_param param;
        param.sched_priority = sched_get_priority_max(SCHED_FIFO);
        
        if (sched_setscheduler(0, SCHED_FIFO, &param) == -1) {
            std::cerr << "Failed to set real-time priority: " << strerror(errno) << std::endl;
        } else {
            std::cout << "Set real-time priority\n";
        }
    }

    void lock_memory() {
        if (mlockall(MCL_CURRENT | MCL_FUTURE) == -1) {
            std::cerr << "Failed to lock memory: " << strerror(errno) << std::endl;
        } else {
            std::cout << "Memory locked to prevent swapping\n";
        }
    }

    void print_stats() {
        auto now = std::chrono::steady_clock::now();
        static auto last_time = now;
        static uint64_t last_requests = 0;
        
        auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_time).count();
        if (duration >= 1000) { // Print every second
            uint64_t current_requests = total_requests.load(std::memory_order_relaxed);
            uint64_t current_connections = connection_count.load(std::memory_order_relaxed);
            uint64_t current_bytes_sent = total_bytes_sent.load(std::memory_order_relaxed);
            uint64_t current_bytes_received = total_bytes_received.load(std::memory_order_relaxed);
            
            double rps = (current_requests - last_requests) * 1000.0 / duration;
            double mbps_sent = (current_bytes_sent * 8.0) / (duration * 1000.0);
            double mbps_received = (current_bytes_received * 8.0) / (duration * 1000.0);
            
            std::cout << std::format(
                "Stats: {} req/s, {} conn, {:.2f} Mbps sent, {:.2f} Mbps received\n",
                static_cast<uint64_t>(rps), current_connections, mbps_sent, mbps_received
            );
            
            last_time = now;
            last_requests = current_requests;
        }
    }

    void cleanup() {
        if (epoll_fd != -1) {
            close(epoll_fd);
            epoll_fd = -1;
        }
        if (server_fd != -1) {
            close(server_fd);
            server_fd = -1;
        }
        
        // Close all connections
        for (auto& conn : connections) {
            if (conn) {
                close(conn->fd);
            }
        }
    }
};

int main(int argc, char* argv[]) {
    int port = 8080;
    int cpu_core = -1;
    
    // Parse command line arguments
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-p" || arg == "--port") {
            if (i + 1 < argc) {
                try {
                    port = std::stoi(argv[++i]);
                } catch (const std::exception& e) {
                    std::cerr << "Invalid port number\n";
                    return 1;
                }
            }
        } else if (arg == "-c" || arg == "--cpu") {
            if (i + 1 < argc) {
                try {
                    cpu_core = std::stoi(argv[++i]);
                } catch (const std::exception& e) {
                    std::cerr << "Invalid CPU core number\n";
                    return 1;
                }
            }
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: " << argv[0] << " [options]\n";
            std::cout << "Options:\n";
            std::cout << "  -p, --port PORT    Server port (default: 8080)\n";
            std::cout << "  -c, --cpu CORE     CPU core for affinity (default: any)\n";
            std::cout << "  -h, --help         Show this help\n";
            return 0;
        }
    }

    std::cout << "High-Frequency Socket Server (C++20)\n";
    std::cout << "Optimized for maximum performance and low latency\n\n";

    HighFrequencySocketServer server(port, cpu_core);
    
    // Handle Ctrl+C gracefully
    signal(SIGINT, [](int) {
        std::cout << "\nShutting down server...\n";
        exit(0);
    });

    server.run();

    return 0;
}
