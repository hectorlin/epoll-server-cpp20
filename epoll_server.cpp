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

class EpollServer {
private:
    int server_fd;
    int epoll_fd;
    int port;
    bool running;
    static constexpr int MAX_EVENTS = 1024;
    static constexpr int BUFFER_SIZE = 4096;

public:
    explicit EpollServer(int port) : server_fd(-1), epoll_fd(-1), port(port), running(false) {}
    
    ~EpollServer() {
        cleanup();
    }

    bool initialize() {
        // Create server socket
        server_fd = socket(AF_INET, SOCK_STREAM, 0);
        if (server_fd == -1) {
            std::cerr << "Failed to create socket: " << strerror(errno) << std::endl;
            return false;
        }

        // Set socket to non-blocking
        int flags = fcntl(server_fd, F_GETFL, 0);
        if (fcntl(server_fd, F_SETFL, flags | O_NONBLOCK) == -1) {
            std::cerr << "Failed to set socket to non-blocking: " << strerror(errno) << std::endl;
            return false;
        }

        // Set SO_REUSEADDR option
        int opt = 1;
        if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) == -1) {
            std::cerr << "Failed to set SO_REUSEADDR: " << strerror(errno) << std::endl;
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

        // Listen for connections
        if (listen(server_fd, SOMAXCONN) == -1) {
            std::cerr << "Failed to listen: " << strerror(errno) << std::endl;
            return false;
        }

        // Create epoll instance
        epoll_fd = epoll_create1(0);
        if (epoll_fd == -1) {
            std::cerr << "Failed to create epoll instance: " << strerror(errno) << std::endl;
            return false;
        }

        // Add server socket to epoll
        epoll_event event{};
        event.events = EPOLLIN;
        event.data.fd = server_fd;
        if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, server_fd, &event) == -1) {
            std::cerr << "Failed to add server socket to epoll: " << strerror(errno) << std::endl;
            return false;
        }

        std::cout << std::format("Server initialized on port {}\n", port);
        return true;
    }

    void run() {
        if (!initialize()) {
            return;
        }

        running = true;
        std::vector<epoll_event> events(MAX_EVENTS);
        
        std::cout << "Epoll server started. Waiting for connections...\n";

        while (running) {
            int num_events = epoll_wait(epoll_fd, events.data(), MAX_EVENTS, -1);
            
            if (num_events == -1) {
                if (errno == EINTR) {
                    continue; // Interrupted by signal, continue
                }
                std::cerr << "epoll_wait failed: " << strerror(errno) << std::endl;
                break;
            }

            for (int i = 0; i < num_events; ++i) {
                int fd = events[i].data.fd;
                uint32_t event_mask = events[i].events;

                if (fd == server_fd) {
                    handle_new_connection();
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
    }

private:
    void handle_new_connection() {
        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        
        int client_fd = accept(server_fd, (sockaddr*)&client_addr, &client_len);
        if (client_fd == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return; // No more connections to accept
            }
            std::cerr << "Failed to accept connection: " << strerror(errno) << std::endl;
            return;
        }

        // Set client socket to non-blocking
        int flags = fcntl(client_fd, F_GETFL, 0);
        if (fcntl(client_fd, F_SETFL, flags | O_NONBLOCK) == -1) {
            std::cerr << "Failed to set client socket to non-blocking: " << strerror(errno) << std::endl;
            close(client_fd);
            return;
        }

        // Add client socket to epoll
        epoll_event event{};
        event.events = EPOLLIN | EPOLLHUP | EPOLLERR;
        event.data.fd = client_fd;
        if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, client_fd, &event) == -1) {
            std::cerr << "Failed to add client socket to epoll: " << strerror(errno) << std::endl;
            close(client_fd);
            return;
        }

        std::cout << std::format("New client connected: {}:{}\n", 
                                inet_ntoa(client_addr.sin_addr), 
                                ntohs(client_addr.sin_port));
    }

    void handle_client_data(int client_fd) {
        char buffer[BUFFER_SIZE];
        ssize_t bytes_read = read(client_fd, buffer, BUFFER_SIZE - 1);
        
        if (bytes_read > 0) {
            buffer[bytes_read] = '\0';
            std::cout << std::format("Received from client {}: {}\n", client_fd, buffer);
            
            // Echo the message back to the client
            std::string response = std::format("Echo: {}", buffer);
            ssize_t bytes_sent = write(client_fd, response.c_str(), response.length());
            if (bytes_sent == -1) {
                std::cerr << "Failed to send response to client " << client_fd << ": " << strerror(errno) << std::endl;
            }
        } else if (bytes_read == 0) {
            // Client closed connection
            handle_client_disconnect(client_fd);
        } else {
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                std::cerr << "Error reading from client " << client_fd << ": " << strerror(errno) << std::endl;
                handle_client_disconnect(client_fd);
            }
        }
    }

    void handle_client_disconnect(int client_fd) {
        std::cout << "Client " << client_fd << " disconnected\n";
        
        // Remove from epoll
        epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, nullptr);
        
        // Close socket
        close(client_fd);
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
    }
};

int main(int argc, char* argv[]) {
    int port = 8080; // Default port
    
    if (argc > 1) {
        try {
            port = std::stoi(argv[1]);
        } catch (const std::exception& e) {
            std::cerr << "Invalid port number: " << argv[1] << std::endl;
            return 1;
        }
    }

    EpollServer server(port);
    server.run();

    return 0;
}
