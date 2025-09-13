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

class LatencyTestClient {
private:
    int client_fd;
    std::string server_ip;
    int port;
    std::vector<double> latencies;
    static constexpr int BUFFER_SIZE = 4096;

public:
    LatencyTestClient(const std::string& ip, int port) : client_fd(-1), server_ip(ip), port(port) {}
    
    ~LatencyTestClient() {
        if (client_fd != -1) {
            close(client_fd);
        }
    }

    bool connect() {
        client_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (client_fd == -1) {
            std::cerr << "Failed to create socket: " << strerror(errno) << std::endl;
            return false;
        }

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

    double measure_round_trip_latency(const std::string& message) {
        if (client_fd == -1) {
            std::cerr << "Not connected to server\n";
            return -1.0;
        }

        // Record start time
        auto start = std::chrono::high_resolution_clock::now();
        
        // Send message
        ssize_t bytes_sent = write(client_fd, message.c_str(), message.length());
        if (bytes_sent == -1) {
            std::cerr << "Failed to send message: " << strerror(errno) << std::endl;
            return -1.0;
        }

        // Receive response
        char buffer[BUFFER_SIZE];
        ssize_t bytes_read = read(client_fd, buffer, sizeof(buffer) - 1);
        
        if (bytes_read <= 0) {
            std::cerr << "Failed to receive response: " << strerror(errno) << std::endl;
            return -1.0;
        }

        // Record end time
        auto end = std::chrono::high_resolution_clock::now();
        
        // Calculate latency in microseconds
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(end - start);
        return duration.count();
    }

    void run_latency_test(int num_tests = 1000, const std::string& test_message = "latency_test") {
        if (!connect()) {
            return;
        }

        std::cout << std::format("Running {} latency tests...\n", num_tests);
        std::cout << "Test message: \"" << test_message << "\"\n\n";

        latencies.clear();
        latencies.reserve(num_tests);

        int successful_tests = 0;
        int failed_tests = 0;

        for (int i = 0; i < num_tests; ++i) {
            double latency = measure_round_trip_latency(test_message);
            
            if (latency >= 0) {
                latencies.push_back(latency);
                successful_tests++;
                
                // Progress indicator
                if ((i + 1) % 100 == 0) {
                    std::cout << std::format("Completed {}/{} tests\r", i + 1, num_tests);
                    std::cout.flush();
                }
            } else {
                failed_tests++;
            }
        }

        std::cout << "\n\n";
        print_statistics(successful_tests, failed_tests);
    }

    void run_throughput_test(int duration_seconds = 10, const std::string& test_message = "throughput_test") {
        if (!connect()) {
            return;
        }

        std::cout << std::format("Running throughput test for {} seconds...\n", duration_seconds);
        std::cout << "Test message: \"" << test_message << "\"\n\n";

        latencies.clear();
        int successful_tests = 0;
        int failed_tests = 0;

        auto start_time = std::chrono::high_resolution_clock::now();
        auto end_time = start_time + std::chrono::seconds(duration_seconds);

        while (std::chrono::high_resolution_clock::now() < end_time) {
            double latency = measure_round_trip_latency(test_message);
            
            if (latency >= 0) {
                latencies.push_back(latency);
                successful_tests++;
            } else {
                failed_tests++;
            }
        }

        std::cout << "\n";
        print_statistics(successful_tests, failed_tests);
        
        // Calculate throughput
        double actual_duration = std::chrono::duration<double>(
            std::chrono::high_resolution_clock::now() - start_time
        ).count();
        
        double throughput = successful_tests / actual_duration;
        std::cout << std::format("Throughput: {:.2f} requests/second\n", throughput);
    }

private:
    void print_statistics(int successful_tests, int failed_tests) {
        if (latencies.empty()) {
            std::cout << "No successful measurements!\n";
            return;
        }

        // Sort for percentile calculations
        std::sort(latencies.begin(), latencies.end());

        // Calculate statistics
        double min_latency = *std::min_element(latencies.begin(), latencies.end());
        double max_latency = *std::max_element(latencies.begin(), latencies.end());
        double avg_latency = std::accumulate(latencies.begin(), latencies.end(), 0.0) / latencies.size();

        // Calculate percentiles
        auto percentile = [&](double p) -> double {
            size_t index = static_cast<size_t>((p / 100.0) * (latencies.size() - 1));
            return latencies[index];
        };

        double p50 = percentile(50);
        double p90 = percentile(90);
        double p95 = percentile(95);
        double p99 = percentile(99);
        double p99_9 = percentile(99.9);

        // Print results
        std::cout << std::format("=== Latency Test Results ===\n");
        std::cout << std::format("Successful tests: {}\n", successful_tests);
        std::cout << std::format("Failed tests: {}\n", failed_tests);
        std::cout << std::format("Success rate: {:.2f}%\n", 
                                (double)successful_tests / (successful_tests + failed_tests) * 100);
        std::cout << "\n";
        
        std::cout << std::format("Latency Statistics (microseconds):\n");
        std::cout << std::format("  Minimum:  {:8.2f} μs\n", min_latency);
        std::cout << std::format("  Average:  {:8.2f} μs\n", avg_latency);
        std::cout << std::format("  Maximum:  {:8.2f} μs\n", max_latency);
        std::cout << "\n";
        
        std::cout << std::format("Percentiles (microseconds):\n");
        std::cout << std::format("  50th:     {:8.2f} μs\n", p50);
        std::cout << std::format("  90th:     {:8.2f} μs\n", p90);
        std::cout << std::format("  95th:     {:8.2f} μs\n", p95);
        std::cout << std::format("  99th:     {:8.2f} μs\n", p99);
        std::cout << std::format("  99.9th:   {:8.2f} μs\n", p99_9);
        std::cout << "\n";
    }

    void disconnect() {
        if (client_fd != -1) {
            close(client_fd);
            client_fd = -1;
            std::cout << "Disconnected from server\n";
        }
    }
};

void print_usage(const char* program_name) {
    std::cout << std::format("Usage: {} [options]\n", program_name);
    std::cout << "Options:\n";
    std::cout << "  -h, --host HOST     Server host (default: 127.0.0.1)\n";
    std::cout << "  -p, --port PORT     Server port (default: 8080)\n";
    std::cout << "  -n, --num-tests N   Number of latency tests (default: 1000)\n";
    std::cout << "  -d, --duration S    Throughput test duration in seconds (default: 10)\n";
    std::cout << "  -m, --message MSG   Test message (default: latency_test)\n";
    std::cout << "  -t, --throughput    Run throughput test instead of latency test\n";
    std::cout << "  --help              Show this help message\n";
}

int main(int argc, char* argv[]) {
    std::string server_ip = "127.0.0.1";
    int port = 8080;
    int num_tests = 1000;
    int duration = 10;
    std::string test_message = "latency_test";
    bool throughput_mode = false;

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
        } else if (arg == "-n" || arg == "--num-tests") {
            if (i + 1 < argc) {
                try {
                    num_tests = std::stoi(argv[++i]);
                } catch (const std::exception& e) {
                    std::cerr << "Error: Invalid number of tests\n";
                    return 1;
                }
            } else {
                std::cerr << "Error: --num-tests requires an argument\n";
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
        } else if (arg == "-t" || arg == "--throughput") {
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

    LatencyTestClient client(server_ip, port);
    
    if (throughput_mode) {
        client.run_throughput_test(duration, test_message);
    } else {
        client.run_latency_test(num_tests, test_message);
    }

    return 0;
}
