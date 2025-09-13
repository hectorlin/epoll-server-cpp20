#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstring>
#include <string>
#include <format>

class TestClient {
private:
    int client_fd;
    std::string server_ip;
    int port;

public:
    TestClient(const std::string& ip, int port) : client_fd(-1), server_ip(ip), port(port) {}
    
    ~TestClient() {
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

    void send_message(const std::string& message) {
        if (client_fd == -1) {
            std::cerr << "Not connected to server\n";
            return;
        }

        ssize_t bytes_sent = write(client_fd, message.c_str(), message.length());
        if (bytes_sent == -1) {
            std::cerr << "Failed to send message: " << strerror(errno) << std::endl;
            return;
        }

        std::cout << "Sent: " << message << std::endl;
    }

    std::string receive_response() {
        if (client_fd == -1) {
            std::cerr << "Not connected to server\n";
            return "";
        }

        char buffer[4096];
        ssize_t bytes_read = read(client_fd, buffer, sizeof(buffer) - 1);
        
        if (bytes_read > 0) {
            buffer[bytes_read] = '\0';
            return std::string(buffer);
        } else if (bytes_read == 0) {
            std::cout << "Server closed connection\n";
            return "";
        } else {
            std::cerr << "Failed to receive response: " << strerror(errno) << std::endl;
            return "";
        }
    }

    void disconnect() {
        if (client_fd != -1) {
            close(client_fd);
            client_fd = -1;
            std::cout << "Disconnected from server\n";
        }
    }
};

int main(int argc, char* argv[]) {
    std::string server_ip = "127.0.0.1";
    int port = 8080;

    if (argc > 1) {
        server_ip = argv[1];
    }
    if (argc > 2) {
        try {
            port = std::stoi(argv[2]);
        } catch (const std::exception& e) {
            std::cerr << "Invalid port number: " << argv[2] << std::endl;
            return 1;
        }
    }

    TestClient client(server_ip, port);
    
    if (!client.connect()) {
        return 1;
    }

    std::cout << "\nTest client started. Type messages to send to server (type 'quit' to exit):\n";
    
    std::string input;
    while (std::getline(std::cin, input)) {
        if (input == "quit") {
            break;
        }
        
        if (!input.empty()) {
            client.send_message(input);
            std::string response = client.receive_response();
            if (!response.empty()) {
                std::cout << "Server response: " << response << std::endl;
            }
        }
    }

    client.disconnect();
    return 0;
}
