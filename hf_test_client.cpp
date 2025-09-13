#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#include <string>
#include <format>
#include <chrono>
#include <vector>
#include <numeric>
#include <algorithm>
#include <iomanip>
#include <thread>
#include <atomic>
#include <array>
#include <span>
#include <sched.h>
#include <sys/resource.h>
#include <pthread.h>
#include <netinet/tcp.h>
#include <fcntl.h>

class HighFrequencyTestClient {
private:
    int client_fd;
    std::string server_ip;
    int port;
    int cpu_core;
    
    // Performance tracking
    std::atomic<uint64_t> requests_sent{0};
    std::atomic<uint64_t> responses_received{0};
    std::atomic<uint64_t> bytes_sent{0};
    std::atomic<uint64_t> bytes_received{0};
    std::atomic<uint64_t> errors{0};
    
    // Latency measurement
    std::vector<double> latencies;
    std::mutex latencies_mutex;
    
    // Test configuration
    int num_threads;
    int requests_per_thread;
    std::string test_message;
    bool burst_mode;
    int burst_size;
    
    static constexpr int BUFFER_SIZE = 8192;

public:
    HighFrequencyTestClient(const std::string& ip, int port, int cpu_core = -1) 
        : client_fd(-1), server_ip(ip), port(port), cpu_core(cpu_core),
          num_threads(1), requests_per_thread(1000), test_message("hf_test"),
          burst_mode(false), burst_size(10) {}
    
    ~HighFrequencyTestClient() {
        if (client_fd != -1) {
            close(client_fd);
        }
    }

    void set_test_config(int threads, int requests, const std::string& message, 
                        bool burst = false, int burst_sz = 10) {
        num_threads = threads;
        requests_per_thread = requests;
        test_message = message;
        burst_mode = burst;
        burst_size = burst_sz;
    }

    bool connect() {
        client_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (client_fd == -1) {
            std::cerr << "Failed to create socket: " << strerror(errno) << std::endl;
            return false;
        }

        // Optimize socket for high performance
        optimize_socket(client_fd);

        sockaddr_in server_addr{};
        server_addr.sin_family = AF_INET;
        server_addr.sin_port = htons(port);
        
        if (inet_pton(AF_INET, server_ip.c_str(), &server_addr.sin_addr) <= 0) {
            std::cerr << "Invalid address: " << server_ip << std::endl;
            return false;
        }

        if (::connect(client_fd, (sockaddr*)&server_addr, sizeof(server_addr)) == -1) {
            std::cerr << "Failed to connect to server: " << strerror(errno) << std::endl;
            return false;
        }

        std::cout << std::format("Connected to server {}:{}\n", server_ip, port);
        return true;
    }

    void run_single_thread_test() {
        if (!connect()) {
            return;
        }

        std::cout << std::format("Running single-thread test: {} requests\n", requests_per_thread);
        
        auto start_time = std::chrono::high_resolution_clock::now();
        
        for (int i = 0; i < requests_per_thread; ++i) {
            if (burst_mode && i % burst_size == 0) {
                // Send burst of requests
                for (int j = 0; j < burst_size && i + j < requests_per_thread; ++j) {
                    send_request();
                }
                // Receive all responses
                for (int j = 0; j < burst_size && i + j < requests_per_thread; ++j) {
                    receive_response();
                }
                i += burst_size - 1; // Adjust loop counter
            } else {
                send_request();
                receive_response();
            }
        }
        
        auto end_time = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
        
        print_results(duration.count());
    }

    void run_multi_thread_test() {
        std::cout << std::format("Running multi-thread test: {} threads, {} requests each\n", 
                                num_threads, requests_per_thread);
        
        std::vector<std::thread> threads;
        auto start_time = std::chrono::high_resolution_clock::now();
        
        for (int t = 0; t < num_threads; ++t) {
            threads.emplace_back([this, t]() {
                // Set CPU affinity for this thread
                if (cpu_core >= 0) {
                    set_thread_cpu_affinity(cpu_core + t);
                }
                
                // Each thread gets its own connection
                int thread_fd = socket(AF_INET, SOCK_STREAM, 0);
                if (thread_fd == -1) {
                    errors.fetch_add(1, std::memory_order_relaxed);
                    return;
                }
                
                optimize_socket(thread_fd);
                
                sockaddr_in server_addr{};
                server_addr.sin_family = AF_INET;
                server_addr.sin_port = htons(port);
                inet_pton(AF_INET, server_ip.c_str(), &server_addr.sin_addr);
                
                if (::connect(thread_fd, (sockaddr*)&server_addr, sizeof(server_addr)) == -1) {
                    errors.fetch_add(1, std::memory_order_relaxed);
                    close(thread_fd);
                    return;
                }
                
                // Run test for this thread
                for (int i = 0; i < requests_per_thread; ++i) {
                    if (burst_mode && i % burst_size == 0) {
                        // Send burst
                        for (int j = 0; j < burst_size && i + j < requests_per_thread; ++j) {
                            send_request_thread(thread_fd);
                        }
                        // Receive burst
                        for (int j = 0; j < burst_size && i + j < requests_per_thread; ++j) {
                            receive_response_thread(thread_fd);
                        }
                        i += burst_size - 1;
                    } else {
                        send_request_thread(thread_fd);
                        receive_response_thread(thread_fd);
                    }
                }
                
                close(thread_fd);
            });
        }
        
        // Wait for all threads to complete
        for (auto& thread : threads) {
            thread.join();
        }
        
        auto end_time = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end_time - start_time);
        
        print_results(duration.count());
    }

    void run_throughput_test(int duration_seconds) {
        if (!connect()) {
            return;
        }

        std::cout << std::format("Running throughput test for {} seconds\n", duration_seconds);
        
        auto start_time = std::chrono::high_resolution_clock::now();
        auto end_time = start_time + std::chrono::seconds(duration_seconds);
        
        while (std::chrono::high_resolution_clock::now() < end_time) {
            send_request();
            receive_response();
        }
        
        auto actual_duration = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::high_resolution_clock::now() - start_time
        );
        
        print_throughput_results(actual_duration.count());
    }

private:
    void send_request() {
        std::string message = test_message + "\n";
        ssize_t bytes_sent = write(client_fd, message.c_str(), message.length());
        
        if (bytes_sent > 0) {
            requests_sent.fetch_add(1, std::memory_order_relaxed);
            this->bytes_sent.fetch_add(bytes_sent, std::memory_order_relaxed);
        } else {
            errors.fetch_add(1, std::memory_order_relaxed);
        }
    }

    void receive_response() {
        char buffer[BUFFER_SIZE];
        ssize_t bytes_read = read(client_fd, buffer, sizeof(buffer));
        
        if (bytes_read > 0) {
            responses_received.fetch_add(1, std::memory_order_relaxed);
            bytes_received.fetch_add(bytes_read, std::memory_order_relaxed);
        } else if (bytes_read == 0) {
            // Server closed connection
            errors.fetch_add(1, std::memory_order_relaxed);
        } else {
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                errors.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }

    void send_request_thread(int fd) {
        std::string message = test_message + "\n";
        ssize_t bytes_sent = write(fd, message.c_str(), message.length());
        
        if (bytes_sent > 0) {
            requests_sent.fetch_add(1, std::memory_order_relaxed);
            this->bytes_sent.fetch_add(bytes_sent, std::memory_order_relaxed);
        } else {
            errors.fetch_add(1, std::memory_order_relaxed);
        }
    }

    void receive_response_thread(int fd) {
        char buffer[BUFFER_SIZE];
        ssize_t bytes_read = read(fd, buffer, sizeof(buffer));
        
        if (bytes_read > 0) {
            responses_received.fetch_add(1, std::memory_order_relaxed);
            bytes_received.fetch_add(bytes_read, std::memory_order_relaxed);
        } else if (bytes_read == 0) {
            errors.fetch_add(1, std::memory_order_relaxed);
        } else {
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                errors.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }

    void optimize_socket(int fd) {
        // Set TCP_NODELAY for low latency
        int opt = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));
        
        // Keep socket blocking for simplicity
        // int flags = fcntl(fd, F_GETFL, 0);
        // fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        
        // Set buffer sizes
        int rcvbuf = 64 * 1024; // 64KB
        int sndbuf = 64 * 1024; // 64KB
        setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof(rcvbuf));
        setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));
    }

    void set_thread_cpu_affinity(int core) {
        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);
        CPU_SET(core, &cpuset);
        
        if (pthread_setaffinity_np(pthread_self(), sizeof(cpuset), &cpuset) == -1) {
            std::cerr << "Failed to set thread CPU affinity: " << strerror(errno) << std::endl;
        }
    }

    void print_results(double duration_us) {
        uint64_t total_requests = requests_sent.load(std::memory_order_relaxed);
        uint64_t total_responses = responses_received.load(std::memory_order_relaxed);
        uint64_t total_errors = errors.load(std::memory_order_relaxed);
        uint64_t total_bytes_sent = bytes_sent.load(std::memory_order_relaxed);
        uint64_t total_bytes_received = bytes_received.load(std::memory_order_relaxed);
        
        double duration_seconds = duration_us / 1e6;
        double rps = total_requests / duration_seconds;
        double mbps_sent = (total_bytes_sent * 8.0) / (duration_seconds * 1e6);
        double mbps_received = (total_bytes_received * 8.0) / (duration_seconds * 1e6);
        
        std::cout << "\n=== High-Frequency Test Results ===\n";
        std::cout << std::format("Duration: {:.3f} seconds\n", duration_seconds);
        std::cout << std::format("Requests sent: {}\n", total_requests);
        std::cout << std::format("Responses received: {}\n", total_responses);
        std::cout << std::format("Errors: {}\n", total_errors);
        std::cout << std::format("Success rate: {:.2f}%\n", 
                                (double)total_responses / total_requests * 100);
        std::cout << std::format("Requests per second: {:.0f}\n", rps);
        std::cout << std::format("Mbps sent: {:.2f}\n", mbps_sent);
        std::cout << std::format("Mbps received: {:.2f}\n", mbps_received);
        std::cout << std::format("Average latency: {:.2f} μs\n", 
                                duration_us / total_requests);
    }

    void print_throughput_results(double duration_us) {
        uint64_t total_requests = requests_sent.load(std::memory_order_relaxed);
        uint64_t total_responses = responses_received.load(std::memory_order_relaxed);
        uint64_t total_errors = errors.load(std::memory_order_relaxed);
        
        double duration_seconds = duration_us / 1e6;
        double rps = total_requests / duration_seconds;
        
        std::cout << "\n=== Throughput Test Results ===\n";
        std::cout << std::format("Duration: {:.3f} seconds\n", duration_seconds);
        std::cout << std::format("Total requests: {}\n", total_requests);
        std::cout << std::format("Total responses: {}\n", total_responses);
        std::cout << std::format("Errors: {}\n", total_errors);
        std::cout << std::format("Success rate: {:.2f}%\n", 
                                (double)total_responses / total_requests * 100);
        std::cout << std::format("Throughput: {:.0f} requests/second\n", rps);
    }
};

void print_usage(const char* program_name) {
    std::cout << std::format("Usage: {} [options]\n", program_name);
    std::cout << "Options:\n";
    std::cout << "  -h, --host HOST         Server host (default: 127.0.0.1)\n";
    std::cout << "  -p, --port PORT         Server port (default: 8080)\n";
    std::cout << "  -t, --threads N         Number of threads (default: 1)\n";
    std::cout << "  -r, --requests N        Requests per thread (default: 1000)\n";
    std::cout << "  -d, --duration S        Throughput test duration in seconds\n";
    std::cout << "  -m, --message MSG       Test message (default: hf_test)\n";
    std::cout << "  -b, --burst N           Burst size for burst mode (default: 10)\n";
    std::cout << "  --burst-mode            Enable burst mode\n";
    std::cout << "  -c, --cpu CORE          CPU core for affinity\n";
    std::cout << "  --throughput            Run throughput test\n";
    std::cout << "  --help                  Show this help message\n";
}

int main(int argc, char* argv[]) {
    std::string server_ip = "127.0.0.1";
    int port = 8080;
    int num_threads = 1;
    int requests_per_thread = 1000;
    int duration = 0;
    std::string test_message = "hf_test";
    int burst_size = 10;
    bool burst_mode = false;
    bool throughput_mode = false;
    int cpu_core = -1;

    // Parse command line arguments
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        
        if (arg == "-h" || arg == "--host") {
            if (i + 1 < argc) {
                server_ip = argv[++i];
            } else {
                std::cerr << "Error: --host requires an argument\n";
                return 1;
            }
        } else if (arg == "-p" || arg == "--port") {
            if (i + 1 < argc) {
                try {
                    port = std::stoi(argv[++i]);
                } catch (const std::exception& e) {
                    std::cerr << "Error: Invalid port number\n";
                    return 1;
                }
            } else {
                std::cerr << "Error: --port requires an argument\n";
                return 1;
            }
        } else if (arg == "-t" || arg == "--threads") {
            if (i + 1 < argc) {
                try {
                    num_threads = std::stoi(argv[++i]);
                } catch (const std::exception& e) {
                    std::cerr << "Error: Invalid number of threads\n";
                    return 1;
                }
            } else {
                std::cerr << "Error: --threads requires an argument\n";
                return 1;
            }
        } else if (arg == "-r" || arg == "--requests") {
            if (i + 1 < argc) {
                try {
                    requests_per_thread = std::stoi(argv[++i]);
                } catch (const std::exception& e) {
                    std::cerr << "Error: Invalid number of requests\n";
                    return 1;
                }
            } else {
                std::cerr << "Error: --requests requires an argument\n";
                return 1;
            }
        } else if (arg == "-d" || arg == "--duration") {
            if (i + 1 < argc) {
                try {
                    duration = std::stoi(argv[++i]);
                } catch (const std::exception& e) {
                    std::cerr << "Error: Invalid duration\n";
                    return 1;
                }
            } else {
                std::cerr << "Error: --duration requires an argument\n";
                return 1;
            }
        } else if (arg == "-m" || arg == "--message") {
            if (i + 1 < argc) {
                test_message = argv[++i];
            } else {
                std::cerr << "Error: --message requires an argument\n";
                return 1;
            }
        } else if (arg == "-b" || arg == "--burst") {
            if (i + 1 < argc) {
                try {
                    burst_size = std::stoi(argv[++i]);
                } catch (const std::exception& e) {
                    std::cerr << "Error: Invalid burst size\n";
                    return 1;
                }
            } else {
                std::cerr << "Error: --burst requires an argument\n";
                return 1;
            }
        } else if (arg == "--burst-mode") {
            burst_mode = true;
        } else if (arg == "-c" || arg == "--cpu") {
            if (i + 1 < argc) {
                try {
                    cpu_core = std::stoi(argv[++i]);
                } catch (const std::exception& e) {
                    std::cerr << "Error: Invalid CPU core number\n";
                    return 1;
                }
            } else {
                std::cerr << "Error: --cpu requires an argument\n";
                return 1;
            }
        } else if (arg == "--throughput") {
            throughput_mode = true;
        } else if (arg == "--help") {
            print_usage(argv[0]);
            return 0;
        } else {
            std::cerr << "Error: Unknown argument " << arg << "\n";
            print_usage(argv[0]);
            return 1;
        }
    }

    HighFrequencyTestClient client(server_ip, port, cpu_core);
    client.set_test_config(num_threads, requests_per_thread, test_message, burst_mode, burst_size);
    
    if (throughput_mode) {
        if (duration <= 0) {
            std::cerr << "Error: Throughput mode requires duration > 0\n";
            return 1;
        }
        client.run_throughput_test(duration);
    } else if (num_threads > 1) {
        client.run_multi_thread_test();
    } else {
        client.run_single_thread_test();
    }

    return 0;
}
