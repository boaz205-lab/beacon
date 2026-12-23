#include <iostream>
#include <string>
#include <fstream>
#include <sstream>
#include <thread>
#include <atomic>
#include <chrono>
#include <cstring>

//POSIX Socket headers
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>

using namespace std;

atomic<int> request_count{0};//count requests across multiple threads safely
auto start_time = std::chrono::steady_clock::now();//boot time

// calculate how long server up
long get_uptime_seconds() {
    auto now = std::chrono::steady_clock::now();
    return std::chrono::duration_cast<std::chrono::seconds>(now - start_time).count();
}

std::string build_http_response(const std::string& requested_path) {
    //which file to read
    string file_path = (requested_path == "/") ? "index.html" : requested_path.substr(1);
    //try opening file
    std::ifstream file(file_path);
    if (!file.is_open()) {
        string body = "<h1>404 - File not found</h1>";
        return "HTTP/1.1 404 Not found\r\nContent-Length: " + to_string(body.length()) + "\r\n\r\n" + body;
    }
    //read file to string
    stringstream buffer;
    buffer << file.rdbuf();
    string html_content = buffer.str();

    //inject pulse data
    string uptime_str = to_string(get_uptime_seconds());
    string count_str = to_string(request_count.load());

    //string replacement for placeholders
    size_t pos = html_content.find("{{uptime}}");
    if (pos != std::string::npos) html_content.replace(pos, 10, uptime_str);

    pos = html_content.find("{{count}}");
    if (pos != std::string::npos) html_content.replace(pos, 9, count_str);

    //final response
    string response = "HTTP/1.1 200 OK\r\n";
    response += "Content-Type: text/html\r\n";
    response += "Content-Length: " + std::to_string(html_content.length()) + "\r\n";
    response += "\r\n"; // The critical blank line
    response += html_content;

    return response;
}

//client handler
void handle_client(int client_socket) {
    //read incoming HTTP request int buffer
    char buffer[30000] = {0};
    recv(client_socket, buffer, 30000, 0);
    string request(buffer);

    //parse requested path
    string path = "/";
    size_t start = request.find(' ') + 1;
    size_t end = request.find(' ', start);
    if (start != std::string::npos && end != std::string::npos) {
        path = request.substr(start, end - start);
    }

    cout << "[Request] " << path << "\n";

    //build and send response
    string response = build_http_response(path);
    send(client_socket, response.c_str(), response.length(), 0);


    close(client_socket);
}


int main() {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct sockaddr_in address;
    address.sin_family = AF_INET;//ipv4
    address.sin_addr.s_addr = INADDR_ANY;//accept any ip connection
    address.sin_port = htons(8080);

    //bind
    if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        cerr << "Failed to bind port 8080. Check if another server is running \n";
        return 1;
    }
    listen(server_fd, 10); //waiting queue
    cout << "Server live at http://localhost:8080\n";
    cout << "Ctrl_C to stop\n";

    while (true) {
        int client_socket = accept(server_fd, nullptr, nullptr);
        if (client_socket < 0) continue;

        //incriment global atomic counter
        request_count++;

        //spawn thread to handle client and cleanup
        thread(handle_client, client_socket).detach();
    }
    close(server_fd);
    return 0;
}