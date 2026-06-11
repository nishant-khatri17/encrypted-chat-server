// =============================================================================
// server.cpp — ChatServer Implementation (select()-based async event loop)
// =============================================================================
//
// HOW select() WORKS HERE:
//   1. master_set_  — permanent fd_set of ALL active sockets (listener + clients)
//   2. read_fds     — temporary COPY passed to select() each iteration
//   3. select() modifies read_fds to mark which fds have data ready
//   4. We scan from 0..fd_max_ to find marked fds
//   5. If listener is ready → new connection
//   6. If client fd is ready → read message or handle disconnect
//
// select() is O(n) in the number of fds. For a teaching project this is fine.
// For production with thousands of clients, use epoll() (Linux-only, O(1)).
// =============================================================================

#include "server.h"
#include "../common/protocol.h"

#include <iostream>
#include <sstream>
#include <chrono>
#include <ctime>
#include <algorithm>
#include <stdexcept>
#include <csignal>
#include <cstring>

// POSIX headers
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

// ---------------------------------------------------------------------------
// ANSI colors for server console output
// ---------------------------------------------------------------------------
#define RESET   "\033[0m"
#define BOLD    "\033[1m"
#define GREEN   "\033[32m"
#define YELLOW  "\033[33m"
#define CYAN    "\033[36m"
#define RED     "\033[31m"
#define MAGENTA "\033[35m"

// ---------------------------------------------------------------------------
// Global pointer for signal handler (SIGINT → graceful shutdown)
// ---------------------------------------------------------------------------
static ChatServer* g_server = nullptr;

static void signalHandler(int) {
    std::cout << "\n" << YELLOW << "[SERVER] Shutting down gracefully..." << RESET << "\n";
    if (g_server) g_server->stop();
}

// ---------------------------------------------------------------------------
// Constructor / Destructor
// ---------------------------------------------------------------------------

ChatServer::ChatServer(int port) : port_(port) {
    FD_ZERO(&master_set_);
    g_server = this;

    // Register signal handlers for graceful shutdown
    std::signal(SIGINT,  signalHandler);
    std::signal(SIGTERM, signalHandler);
}

ChatServer::~ChatServer() {
    if (listener_fd_ >= 0) ::close(listener_fd_);
    if (log_file_.is_open()) log_file_.close();
    g_server = nullptr;
}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------

void ChatServer::setupListenerSocket() {
    // 1. Create TCP socket
    listener_fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listener_fd_ < 0)
        throw std::runtime_error("socket() failed: " + std::string(strerror(errno)));

    // 2. Set SO_REUSEADDR so we can restart the server immediately
    //    without waiting for TIME_WAIT to expire
    int opt = 1;
    if (::setsockopt(listener_fd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0)
        throw std::runtime_error("setsockopt() failed: " + std::string(strerror(errno)));

    // 3. Bind to all interfaces on the specified port
    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY; // accept on all network interfaces
    addr.sin_port        = htons(static_cast<uint16_t>(port_));

    if (::bind(listener_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
        throw std::runtime_error("bind() failed: " + std::string(strerror(errno)));

    // 4. Start listening — backlog of 10 pending connections
    if (::listen(listener_fd_, 10) < 0)
        throw std::runtime_error("listen() failed: " + std::string(strerror(errno)));

    // 5. Add listener to master fd_set
    FD_SET(listener_fd_, &master_set_);
    fd_max_ = listener_fd_;
}

void ChatServer::setupLogFile() {
    log_file_.open("chat_server.log", std::ios::app);
    if (!log_file_.is_open()) {
        std::cerr << YELLOW << "[WARN] Could not open chat_server.log — continuing without file log\n" << RESET;
    }
}

// ---------------------------------------------------------------------------
// stop()
// ---------------------------------------------------------------------------

void ChatServer::stop() {
    running_ = false;
}

// ---------------------------------------------------------------------------
// Main Event Loop — run()
// ---------------------------------------------------------------------------

void ChatServer::run() {
    setupListenerSocket();
    setupLogFile();

    running_ = true;

    std::cout << BOLD << GREEN
              << "╔══════════════════════════════════════╗\n"
              << "║   Encrypted Async Chat Server v1.0   ║\n"
              << "╚══════════════════════════════════════╝\n"
              << RESET;
    std::cout << CYAN << "[SERVER] Listening on port " << port_ << RESET << "\n\n";
    logEvent("Server started on port " + std::to_string(port_));

    while (running_) {
        // Make a fresh COPY of master_set_ for this iteration.
        // select() modifies the set in-place, so we must pass a copy.
        fd_set read_fds = master_set_;

        // Timeout: 1 second — allows us to check running_ flag periodically
        struct timeval tv { 1, 0 };

        int activity = ::select(fd_max_ + 1, &read_fds, nullptr, nullptr, &tv);

        if (activity < 0) {
            if (errno == EINTR) continue; // interrupted by signal — loop back
            std::cerr << RED << "[ERROR] select() failed: " << strerror(errno) << RESET << "\n";
            break;
        }

        if (activity == 0) continue; // timeout — no activity, loop back

        // Scan all possible fds to find which ones are ready
        for (int fd = 0; fd <= fd_max_ && running_; ++fd) {
            if (!FD_ISSET(fd, &read_fds)) continue; // not ready

            if (fd == listener_fd_) {
                // Listener is readable → new incoming connection
                handleNewConnection();
            } else {
                // Existing client has data (or disconnected)
                handleClientData(fd);
            }
        }
    }

    // Graceful shutdown: notify all clients
    for (int fd : client_mgr_.getAuthenticatedFds()) {
        sendSystem(fd, "Server is shutting down. Goodbye!");
        ::close(fd);
    }
    logEvent("Server stopped.");
    std::cout << GREEN << "[SERVER] Goodbye.\n" << RESET;
}

// ---------------------------------------------------------------------------
// handleNewConnection
// ---------------------------------------------------------------------------

void ChatServer::handleNewConnection() {
    sockaddr_in client_addr{};
    socklen_t   addr_len = sizeof(client_addr);

    int new_fd = ::accept(listener_fd_,
                          reinterpret_cast<sockaddr*>(&client_addr),
                          &addr_len);
    if (new_fd < 0) {
        std::cerr << RED << "[ERROR] accept() failed: " << strerror(errno) << RESET << "\n";
        return;
    }

    // Add to master fd_set
    FD_SET(new_fd, &master_set_);
    if (new_fd > fd_max_) fd_max_ = new_fd;

    // Register in client manager (pre-login state)
    client_mgr_.addClient(new_fd);

    char ip_buf[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &client_addr.sin_addr, ip_buf, sizeof(ip_buf));

    std::cout << CYAN << "[+] New connection: fd=" << new_fd
              << " from " << ip_buf << ":" << ntohs(client_addr.sin_port)
              << RESET << "\n";

    logEvent("New connection: fd=" + std::to_string(new_fd) +
             " from " + ip_buf);

    // Send a welcome prompt
    sendSystem(new_fd, "Welcome! Please login with: /login <username>");
}

// ---------------------------------------------------------------------------
// handleClientData
// ---------------------------------------------------------------------------

void ChatServer::handleClientData(int fd) {
    Message msg = protocol::recvMessage(fd);

    if (msg.type == MessageType::UNKNOWN) {
        // recv returned 0 (clean disconnect) or error
        auto* client = client_mgr_.getByFd(fd);
        std::string name = (client && !client->username.empty())
                           ? client->username : "fd=" + std::to_string(fd);
        disconnectClient(fd, name + " disconnected");
        return;
    }

    dispatch(fd, msg);
}

// ---------------------------------------------------------------------------
// dispatch — route message to the correct handler
// ---------------------------------------------------------------------------

void ChatServer::dispatch(int fd, const Message& msg) {
    // Guard: only LOGIN is allowed before authentication
    auto* client = client_mgr_.getByFd(fd);
    if (!client) return;

    if (!client->authenticated && msg.type != MessageType::LOGIN) {
        sendSystem(fd, "Please login first: LOGIN|<username>");
        return;
    }

    switch (msg.type) {
        case MessageType::LOGIN:   handleLogin(fd, msg);   break;
        case MessageType::MSG:     handleMsg(fd, msg);     break;
        case MessageType::PRIVATE: handlePrivate(fd, msg); break;
        case MessageType::JOIN:    handleJoin(fd, msg);    break;
        case MessageType::LEAVE:   handleLeave(fd, msg);   break;
        case MessageType::LIST:    handleList(fd, msg);    break;
        case MessageType::ROOMS:   handleRooms(fd, msg);   break;
        case MessageType::QUIT:    handleQuit(fd);         break;
        default:
            sendSystem(fd, "Unknown command. Type /help for commands.");
    }
}

// ---------------------------------------------------------------------------
// Command Handlers
// ---------------------------------------------------------------------------

void ChatServer::handleLogin(int fd, const Message& msg) {
    // Expected: LOGIN|<username>
    if (!msg.hasField(1) || msg.field(1).empty()) {
        protocol::sendMessage(fd, MessageType::LOGIN_FAIL, {"Username cannot be empty"});
        return;
    }

    const std::string& username = msg.field(1);

    // Validate: alphanumeric + underscore, max 20 chars
    if (username.size() > 20) {
        protocol::sendMessage(fd, MessageType::LOGIN_FAIL, {"Username too long (max 20)"});
        return;
    }
    for (char c : username) {
        if (!isalnum(c) && c != '_') {
            protocol::sendMessage(fd, MessageType::LOGIN_FAIL,
                {"Username must be alphanumeric (a-z, 0-9, _)"});
            return;
        }
    }

    if (!client_mgr_.setUsername(fd, username)) {
        protocol::sendMessage(fd, MessageType::LOGIN_FAIL,
            {"Username '" + username + "' is already taken"});
        return;
    }

    // Login successful
    protocol::sendMessage(fd, MessageType::LOGIN_OK, {username});
    sendSystem(fd, "Welcome, " + username + "! Type /help to see commands.");

    // Notify everyone else
    broadcastAll(MessageType::SYSTEM,
                 {"🟢 " + username + " has joined the chat!"},
                 fd);

    std::cout << GREEN << "[LOGIN] " << username << " (fd=" << fd << ")\n" << RESET;
    logEvent("LOGIN: " + username);
}

void ChatServer::handleMsg(int fd, const Message& msg) {
    auto* client = client_mgr_.getByFd(fd);
    if (!client) return;

    // Expected: MSG|<sender>|<text>  (client sends MSG||text, server fills sender)
    std::string text = msg.hasField(2) ? msg.field(2)
                     : (msg.hasField(1) ? msg.field(1) : "");
    if (text.empty()) return;

    const std::string& sender = client->username;

    if (client->inRoom()) {
        // Broadcast to room only
        broadcastRoom(client->current_room,
                      MessageType::MSG,
                      {sender, "[" + client->current_room + "] " + text},
                      fd);
        sendSystem(fd, ""); // echo suppressed; client sees own message
        std::cout << MAGENTA << "[ROOM:" << client->current_room << "] "
                  << sender << ": " << text << RESET << "\n";
        logEvent("ROOM[" + client->current_room + "] " + sender + ": " + text);
    } else {
        // Global broadcast
        broadcastAll(MessageType::MSG, {sender, text}, fd);
        std::cout << "[MSG] " << sender << ": " << text << "\n";
        logEvent("MSG " + sender + ": " + text);
    }
}

void ChatServer::handlePrivate(int fd, const Message& msg) {
    auto* sender_info = client_mgr_.getByFd(fd);
    if (!sender_info) return;

    // Expected: PRIVATE|<sender>|<target>|<message>
    // Client sends: PRIVATE||<target>|<message>  (server fills sender)
    std::string target, text;
    if (msg.fields.size() >= 4) {
        target = msg.field(2);
        text   = msg.field(3);
    } else if (msg.fields.size() >= 3) {
        target = msg.field(1);
        text   = msg.field(2);
    } else {
        sendSystem(fd, "Usage: /msg <username> <message>");
        return;
    }

    if (target.empty() || text.empty()) {
        sendSystem(fd, "Usage: /msg <username> <message>");
        return;
    }

    int target_fd = client_mgr_.getFdByUsername(target);
    if (target_fd < 0) {
        sendSystem(fd, "User '" + target + "' not found or not online.");
        return;
    }

    const std::string& sender = sender_info->username;

    // Send to target
    protocol::sendMessage(target_fd, MessageType::PRIVATE,
                          {sender, target, text});
    // Echo back to sender
    protocol::sendMessage(fd, MessageType::PRIVATE,
                          {sender, target, text});

    std::cout << CYAN << "[PM] " << sender << " → " << target << ": " << text << RESET << "\n";
    logEvent("PRIVATE " + sender + " -> " + target + ": " + text);
}

void ChatServer::handleJoin(int fd, const Message& msg) {
    auto* client = client_mgr_.getByFd(fd);
    if (!client) return;

    // Expected: JOIN|<room_name>
    if (!msg.hasField(1) || msg.field(1).empty()) {
        sendSystem(fd, "Usage: /join <room_name>");
        return;
    }

    const std::string& room = msg.field(1);

    // Leave previous room first
    if (client->inRoom()) {
        room_mgr_.leaveRoom(fd, client->current_room);
        broadcastRoom(client->current_room,
                      MessageType::SYSTEM,
                      {client->username + " left the room."},
                      fd);
    }

    // Join new room
    room_mgr_.joinRoom(fd, room);
    client_mgr_.setRoom(fd, room);

    sendSystem(fd, "You joined room: " + room +
               " (" + std::to_string(room_mgr_.roomSize(room)) + " members)");

    broadcastRoom(room,
                  MessageType::SYSTEM,
                  {"🚀 " + client->username + " joined the room!"},
                  fd);

    std::cout << CYAN << "[JOIN] " << client->username
              << " → room:" << room << RESET << "\n";
    logEvent("JOIN " + client->username + " -> " + room);
}

void ChatServer::handleLeave(int fd, const Message& msg) {
    (void)msg;
    auto* client = client_mgr_.getByFd(fd);
    if (!client || !client->inRoom()) {
        sendSystem(fd, "You are not in any room.");
        return;
    }

    const std::string room = client->current_room;
    broadcastRoom(room,
                  MessageType::SYSTEM,
                  {client->username + " left the room."},
                  fd);

    room_mgr_.leaveRoom(fd, room);
    client_mgr_.clearRoom(fd);

    sendSystem(fd, "You left room: " + room);
    logEvent("LEAVE " + client->username + " <- " + room);
}

void ChatServer::handleList(int fd, const Message& msg) {
    (void)msg;
    auto names = client_mgr_.getAllUsernames();
    std::string joined;
    for (size_t i = 0; i < names.size(); ++i) {
        if (i > 0) joined += ',';
        joined += names[i];
    }
    protocol::sendMessage(fd, MessageType::USER_LIST, {joined});
}

void ChatServer::handleRooms(int fd, const Message& msg) {
    (void)msg;
    auto rooms = room_mgr_.getAllRooms();
    std::string joined;
    for (size_t i = 0; i < rooms.size(); ++i) {
        if (i > 0) joined += ',';
        joined += rooms[i] + "(" + std::to_string(room_mgr_.roomSize(rooms[i])) + ")";
    }
    if (joined.empty()) joined = "(no active rooms)";
    protocol::sendMessage(fd, MessageType::ROOM_LIST, {joined});
}

void ChatServer::handleQuit(int fd) {
    auto* client = client_mgr_.getByFd(fd);
    std::string name = (client && !client->username.empty())
                       ? client->username : "fd=" + std::to_string(fd);
    sendSystem(fd, "Goodbye, " + name + "!");
    disconnectClient(fd, name + " quit");
}

// ---------------------------------------------------------------------------
// Routing Helpers
// ---------------------------------------------------------------------------

void ChatServer::broadcastAll(MessageType type,
                               const std::vector<std::string>& fields,
                               int exclude_fd) {
    for (int fd : client_mgr_.getAuthenticatedFds()) {
        if (fd != exclude_fd) {
            protocol::sendMessage(fd, type, fields);
        }
    }
}

void ChatServer::broadcastRoom(const std::string& room,
                                MessageType type,
                                const std::vector<std::string>& fields,
                                int exclude_fd) {
    room_mgr_.forEachMember(room, [&](int fd) {
        protocol::sendMessage(fd, type, fields);
    }, exclude_fd);
}

void ChatServer::sendSystem(int fd, const std::string& text) {
    if (text.empty()) return;
    protocol::sendMessage(fd, MessageType::SYSTEM, {text});
}

// ---------------------------------------------------------------------------
// disconnectClient
// ---------------------------------------------------------------------------

void ChatServer::disconnectClient(int fd, const std::string& reason) {
    auto* client = client_mgr_.getByFd(fd);

    if (client && client->authenticated) {
        // Notify room peers
        if (client->inRoom()) {
            broadcastRoom(client->current_room,
                          MessageType::SYSTEM,
                          {client->username + " disconnected."},
                          fd);
        }
        // Notify global users
        broadcastAll(MessageType::SYSTEM,
                     {"🔴 " + client->username + " left the chat."},
                     fd);
    }

    // Clean up room membership
    room_mgr_.removeClientFromAllRooms(fd);

    // Remove from client manager
    client_mgr_.removeClient(fd);

    // Remove from master fd_set
    FD_CLR(fd, &master_set_);

    // Close the socket
    ::close(fd);

    if (!reason.empty()) {
        std::cout << RED << "[-] " << reason << RESET << "\n";
        logEvent("DISCONNECT: " + reason);
    }

    // Recalculate fd_max_ (required for select() correctness).
    // Must scan the full fd space — after resetting fd_max_ to listener_fd_,
    // a truncated scan would miss any client fds still in master_set_ that
    // are higher than listener_fd_.
    fd_max_ = listener_fd_;
    for (int i = listener_fd_ + 1; i < FD_SETSIZE; ++i) {
        if (FD_ISSET(i, &master_set_)) fd_max_ = i;
    }
}

// ---------------------------------------------------------------------------
// Logging
// ---------------------------------------------------------------------------

void ChatServer::logEvent(const std::string& event) {
    auto now  = std::chrono::system_clock::now();
    auto time = std::chrono::system_clock::to_time_t(now);

    char time_buf[32];
    std::strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", std::localtime(&time));

    std::string entry = "[" + std::string(time_buf) + "] " + event;

    // Console
    std::cout << YELLOW << entry << RESET << "\n";

    // File
    if (log_file_.is_open()) {
        log_file_ << entry << "\n";
        log_file_.flush();
    }
}

// ---------------------------------------------------------------------------
// main()
// ---------------------------------------------------------------------------

int main(int argc, char* argv[]) {
    int port = 9090;  // matches Makefile SERVER_PORT default
    if (argc >= 2) {
        try {
            port = std::stoi(argv[1]);
        } catch (...) {
            std::cerr << "Usage: " << argv[0] << " [port]\n";
            return 1;
        }
    }

    try {
        ChatServer server(port);
        server.run();
    } catch (const std::exception& e) {
        std::cerr << RED << "[FATAL] " << e.what() << RESET << "\n";
        return 1;
    }
    return 0;
}
