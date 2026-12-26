#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <fstream>
#include <iostream>
#include <deque>
#include <arpa/inet.h>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

using namespace std;

constexpr size_t MAX_HEADER = 8192;   // bytes
constexpr size_t MAX_MESSAGE = 2000;  // bytes
constexpr int MAX_CLIENTS = 64;

constexpr size_t MAX_POSTS = 5;        // posts per IP...
constexpr chrono::seconds WINDOW{10};  // ...per 10 seconds

atomic<int> request_count{0};
atomic<int> active_clients{0};
const auto start_time = chrono::steady_clock::now();
mutex chat_mutex;

struct Route { const char* file; const char* type; };

// Only these files can ever be served.
const map<string, Route> ROUTES = {
    {"/",                     {"index.html",                "text/html; charset=utf-8"}},
    {"/chat",                 {"chat/chat.html",            "text/html; charset=utf-8"}},
    {"/static/css/style.css", {"chat/static/css/style.css", "text/css; charset=utf-8"}},
    {"/static/js/script.js",  {"chat/static/js/script.js",  "application/javascript; charset=utf-8"}},
    {"/logo.svg",             {"chat/logo.svg",             "image/svg+xml"}},
    {"/chat.txt",             {"chat.txt",                  "text/plain; charset=utf-8"}},
    {"/static/css/landing.css", {"chat/static/css/landing.css", "text/css; charset=utf-8"}},
    {"/static/js/landing.js",   {"chat/static/js/landing.js",   "application/javascript; charset=utf-8"}},
};

// Security: Prevent directory traversal and injection via room codes
bool is_safe_room_code(const string& code) {
    if (code.empty() || code.length() > 20) return false;
    for (char c : code) {
        // Cast to unsigned char to avoid undefined behavior with negative values
        if (!isalnum(static_cast<unsigned char>(c))) return false; 
    }
    return true;
}

long get_uptime_seconds() {
    return chrono::duration_cast<chrono::seconds>(chrono::steady_clock::now() - start_time).count();
}

string make_response(const string& status, const string& type, const string& body) {
    return "HTTP/1.1 " + status +
           "\r\nContent-Type: " + type +
           "\r\nContent-Length: " + to_string(body.size()) +
           "\r\nCache-Control: no-store"
           "\r\nX-Content-Type-Options: nosniff"
           "\r\nContent-Security-Policy: default-src 'self'; object-src 'none'; "
           "base-uri 'none'; frame-ancestors 'none'; form-action 'self'"
           "\r\nX-Frame-Options: DENY"
           "\r\nReferrer-Policy: no-referrer"
           "\r\nConnection: close\r\n\r\n" + body;
}

string error_response(const string& status) {
    return make_response(status, "text/plain", status);
}

void send_all(int fd, const string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        // MSG_NOSIGNAL: a client that disconnects must not kill the server
        ssize_t n = send(fd, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) return;
        sent += static_cast<size_t>(n);
    }
}

bool read_more(int fd, string& data, chrono::steady_clock::time_point deadline) {
    if (chrono::steady_clock::now() > deadline) return false;
    char chunk[4096];
    ssize_t n = recv(fd, chunk, sizeof(chunk), 0);
    if (n <= 0) return false;
    data.append(chunk, static_cast<size_t>(n));
    return true;
}

string header_value(const string& headers, const string& name) {
    size_t pos = headers.find("\r\n" + name + ":");
    if (pos == string::npos) return "";
    pos += name.size() + 3;
    size_t end = headers.find("\r\n", pos);
    string value = headers.substr(pos, end - pos);
    size_t first = value.find_first_not_of(" \t");
    if (first == string::npos) return "";
    return value.substr(first, value.find_last_not_of(" \t") - first + 1);
}

// X-Forwarded-For is trusted only from a local proxy (Caddy)
string client_ip(int fd, const string& headers) {
    sockaddr_in peer{};
    socklen_t len = sizeof(peer);
    if (getpeername(fd, reinterpret_cast<sockaddr*>(&peer), &len) != 0) return "unknown";

    char buf[INET_ADDRSTRLEN] = "";
    inet_ntop(AF_INET, &peer.sin_addr, buf, sizeof(buf));
    string ip = buf;

    if (ip == "127.0.0.1") {
        const string forwarded = header_value(headers, "x-forwarded-for");
        if (!forwarded.empty()) {
            const string last = forwarded.substr(forwarded.find_last_of(',') + 1);
            const size_t first = last.find_first_not_of(' ');
            if (first != string::npos) return last.substr(first);
        }
    }
    return ip;
}

// Sliding window log
bool is_rate_limited(const string& ip) {
    static mutex rate_mutex;
    static map<string, deque<chrono::steady_clock::time_point>> history;

    lock_guard<mutex> lock(rate_mutex);
    const auto now = chrono::steady_clock::now();

    // Drop idle IPs so the map doesn't keep growing
    if (history.size() > 1000) {
        for (auto it = history.begin(); it != history.end();) {
            if (it->second.empty() || now - it->second.back() >= WINDOW) it = history.erase(it);
            else ++it;
        }
    }

    auto& times = history[ip];
    while (!times.empty() && now - times.front() >= WINDOW) times.pop_front();
    if (times.size() >= MAX_POSTS) return true;
    times.push_back(now);
    return false;
}

string handle_get(string path) {
    path = path.substr(0, path.find('?'));  // drop the query string

    // --- NEW: Dynamic Room Files ---
    // Intercepts requests like /chat_LOBBY1.txt
    if (path.find("/chat_") == 0 && path.length() > 10 && path.substr(path.length() - 4) == ".txt") {
        string room_code = path.substr(6, path.length() - 10);
        if (!is_safe_room_code(room_code)) return error_response("400 Bad Request");
        
        string filename = "chat_" + room_code + ".txt";
        unique_lock<mutex> lock(chat_mutex);
        ifstream file(filename, ios::binary);
        if (!file.is_open()) {
            // Room doesn't exist yet, return empty 200 OK so the frontend doesn't crash
            return make_response("200 OK", "text/plain; charset=utf-8", "");
        }
        ostringstream buffer;
        buffer << file.rdbuf();
        return make_response("200 OK", "text/plain; charset=utf-8", buffer.str());
    }
    // ---------------------------------

    auto it = ROUTES.find(path);
    if (it == ROUTES.end()) return error_response("404 Not Found");

    const bool is_chat = (path == "/chat.txt"); // Legacy fallback
    unique_lock<mutex> lock(chat_mutex, defer_lock);
    if (is_chat) lock.lock();

    ifstream file(it->second.file, ios::binary);
    if (!file.is_open()) {
        if (is_chat) return make_response("200 OK", it->second.type, "");
        return error_response("404 Not Found");
    }
    ostringstream buffer;
    buffer << file.rdbuf();
    string body = buffer.str();

    if (path == "/") {
        const pair<string, string> stats[] = {
            {"{{uptime}}", to_string(get_uptime_seconds())},
            {"{{count}}", to_string(request_count.load())},
        };
        for (const auto& s : stats) {
            size_t pos = body.find(s.first);
            if (pos != string::npos) body.replace(pos, s.first.size(), s.second);
        }
    }
    return make_response("200 OK", it->second.type, body);
}

string handle_post(int fd, const string& path, const string& headers, string body,
                   chrono::steady_clock::time_point deadline) {
    
    string room_code = "";
    bool is_dynamic_chat = false;

    // --- NEW: Dynamic Room POSTs ---
    if (path.find("/chat_") == 0 && path.length() > 10 && path.substr(path.length() - 4) == ".txt") {
        room_code = path.substr(6, path.length() - 10);
        if (!is_safe_room_code(room_code)) return error_response("400 Bad Request");
        is_dynamic_chat = true;
    } else if (path != "/send_msg") {
        return error_response("404 Not Found");
    }
    // -------------------------------

    // Other websites cannot set a custom header without CORS approval, which we never give
    if (header_value(headers, "x-beacon") != "1") return error_response("403 Forbidden");

if (is_rate_limited(client_ip(fd, headers))) return error_response("429 Too Many Requests");

    const string length_text = header_value(headers, "content-length");
    if (length_text.empty() || length_text.size() > 9 ||
        !all_of(length_text.begin(), length_text.end(), [](unsigned char c) { return isdigit(c); }))
        return error_response("400 Bad Request");

    const size_t length = stoul(length_text);
    if (length == 0) return error_response("400 Bad Request");
    if (length > MAX_MESSAGE) return error_response("413 Payload Too Large");

    // The body may arrive in several packets
    while (body.size() < length)
        if (!read_more(fd, body, deadline)) return error_response("400 Bad Request");
    body.resize(length);

    // One message per line
    replace_if(body.begin(), body.end(), [](char c) { return c == '\r' || c == '\n' || c == '\0'; }, ' ');

    lock_guard<mutex> lock(chat_mutex);
    string target_file = is_dynamic_chat ? "chat_" + room_code + ".txt" : "chat.txt";
    
    ofstream out(target_file, ios::app | ios::binary);
    if (!(out << body << '\n' << flush)) return error_response("500 Internal Server Error");
    
    return make_response("200 OK", "text/plain", "");
}

void serve(int fd) {
    const auto deadline = chrono::steady_clock::now() + chrono::seconds(10);
    string data;
    size_t header_end;
    while ((header_end = data.find("\r\n\r\n")) == string::npos) {
        if (data.size() > MAX_HEADER) {
            send_all(fd, error_response("431 Request Header Fields Too Large"));
            return;
        }
        if (!read_more(fd, data, deadline)) return;
    }

    string headers = data.substr(0, header_end + 2);
    istringstream request_line(headers);
    string method, path;
    if (!(request_line >> method >> path)) {
        send_all(fd, error_response("400 Bad Request"));
        return;
    }
    transform(headers.begin(), headers.end(), headers.begin(),
              [](unsigned char c) { return static_cast<char>(tolower(c)); });

    if (method == "GET")
        send_all(fd, handle_get(path));
    else if (method == "POST")
        send_all(fd, handle_post(fd, path, headers, data.substr(header_end + 4), deadline));
    else
        send_all(fd, error_response("405 Method Not Allowed"));
}

void handle_client(int fd) {
    try {
        serve(fd);
    } catch (const exception& e) {
        cerr << "Request failed: " << e.what() << "\n";
    }
    close(fd);
    --active_clients;
}

int main() {
    if (!ifstream("index.html") || !ifstream("chat/chat.html")) {
        cerr << "Page files not found. Run the server from the project root.\n";
        return 1;
    }

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) { perror("socket"); return 1; }

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);  // reachable from your network
    address.sin_port = htons(8080);

    if (bind(server_fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
        perror("bind port 8080");
        return 1;
    }
    if (listen(server_fd, SOMAXCONN) < 0) { perror("listen"); return 1; }
    cout << "Server live at http://localhost:8080" << endl;

    while (true) {
        int fd = accept(server_fd, nullptr, nullptr);
        if (fd < 0) {
            this_thread::sleep_for(chrono::milliseconds(50));  // avoid a busy loop
            continue;
        }
        if (active_clients >= MAX_CLIENTS) { close(fd); continue; }

        timeval timeout{5, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

        ++request_count;
        ++active_clients;
        try {
            thread(handle_client, fd).detach();
        } catch (const system_error& e) {
            cerr << "Could not start thread: " << e.what() << "\n";
            close(fd);
            --active_clients;
        }
    }
}
