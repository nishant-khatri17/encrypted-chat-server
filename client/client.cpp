// =============================================================================
// client.cpp — ChatClient Implementation + main()
// =============================================================================
#include "client.h"
#include "../common/protocol.h"

#include <iostream>
#include <sstream>
#include <thread>
#include <stdexcept>
#include <cstring>
#include <algorithm>

// POSIX headers
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <signal.h>

// ---------------------------------------------------------------------------
// ANSI color codes
// ---------------------------------------------------------------------------
#define RESET    "\033[0m"
#define BOLD     "\033[1m"
#define RED      "\033[31m"
#define GREEN    "\033[32m"
#define YELLOW   "\033[33m"
#define BLUE     "\033[34m"
#define MAGENTA  "\033[35m"
#define CYAN     "\033[36m"
#define WHITE    "\033[37m"
#define BG_BLUE  "\033[44m"

// ---------------------------------------------------------------------------
// Destructor
// ---------------------------------------------------------------------------
ChatClient::~ChatClient() {
    running_ = false;
    if (sock_fd_ >= 0) ::close(sock_fd_);
}

// ---------------------------------------------------------------------------
// connectToServer
// ---------------------------------------------------------------------------
void ChatClient::connectToServer(const std::string& host, int port) {
    // Resolve hostname → IP address using getaddrinfo (supports both IPv4 and hostnames)
    addrinfo hints{}, *res = nullptr;
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    std::string port_str = std::to_string(port);
    int err = ::getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res);
    if (err != 0) {
        throw std::runtime_error("getaddrinfo failed: " + std::string(gai_strerror(err)));
    }

    // Create socket
    sock_fd_ = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (sock_fd_ < 0) {
        ::freeaddrinfo(res);
        throw std::runtime_error("socket() failed: " + std::string(strerror(errno)));
    }

    // Connect to server
    if (::connect(sock_fd_, res->ai_addr, res->ai_addrlen) < 0) {
        ::freeaddrinfo(res);
        throw std::runtime_error("connect() failed: " + std::string(strerror(errno)));
    }

    ::freeaddrinfo(res);

    // Ignore SIGPIPE — prevents crash if server closes connection while we're writing
    ::signal(SIGPIPE, SIG_IGN);

    std::cout << GREEN << "[✓] Connected to " << host << ":" << port << RESET << "\n";
}

// ---------------------------------------------------------------------------
// login
// ---------------------------------------------------------------------------
bool ChatClient::login(const std::string& username) {
    username_ = username;

    // Send LOGIN message
    if (!protocol::sendMessage(sock_fd_, MessageType::LOGIN, {username})) {
        std::cerr << RED << "[✗] Failed to send LOGIN message\n" << RESET;
        return false;
    }

    // Loop: discard any SYSTEM messages (e.g., server welcome prompt) until
    // we get a definitive LOGIN_OK or LOGIN_FAIL response.
    while (true) {
        Message reply = protocol::recvMessage(sock_fd_);

        if (reply.type == MessageType::LOGIN_OK) {
            std::cout << GREEN << "[✓] Logged in as: " << BOLD << username << RESET << "\n";
            return true;
        } else if (reply.type == MessageType::LOGIN_FAIL) {
            std::cerr << RED << "[✗] Login rejected: " << reply.field(1) << RESET << "\n";
            return false;
        } else if (reply.type == MessageType::SYSTEM) {
            // Print server messages (welcome prompt, etc.) and keep waiting
            std::cout << YELLOW << "[SERVER] " << reply.field(1) << RESET << "\n";
        } else if (reply.type == MessageType::UNKNOWN) {
            std::cerr << RED << "[✗] Connection lost during login.\n" << RESET;
            return false;
        }
        // Any other message type: ignore and keep waiting for LOGIN_OK/FAIL
    }
}

// ---------------------------------------------------------------------------
// startReceiver — runs in background thread
// ---------------------------------------------------------------------------
void ChatClient::startReceiver() {
    running_ = true;

    std::thread receiver([this]() {
        while (running_) {
            Message msg = protocol::recvMessage(sock_fd_);

            if (msg.type == MessageType::UNKNOWN) {
                // Server closed connection or decryption failed
                if (running_) {
                    std::cout << "\n" << RED
                              << "[!] Connection to server lost.\n" << RESET;
                    running_ = false;
                }
                break;
            }

            // Print messages with color-coded formatting
            // Move cursor to beginning of line, clear it, then print
            std::cout << "\r\033[K"; // clear current input line

            switch (msg.type) {
                case MessageType::SYSTEM:
                    std::cout << YELLOW << "  [SERVER] " << msg.field(1) << RESET;
                    break;

                case MessageType::MSG: {
                    const std::string& sender = msg.field(1);
                    const std::string& text   = msg.field(2);
                    if (sender == username_) {
                        // Our own echo (shouldn't happen with current server design)
                        std::cout << CYAN << "  [You] " << text << RESET;
                    } else {
                        std::cout << GREEN << BOLD << "  " << sender << RESET
                                  << GREEN << ": " << text << RESET;
                    }
                    break;
                }

                case MessageType::PRIVATE: {
                    const std::string& sender = msg.field(1);
                    const std::string& target = msg.field(2);
                    const std::string& text   = msg.field(3);
                    if (sender == username_) {
                        std::cout << CYAN << "  [PM → " << target << "] " << text << RESET;
                    } else {
                        std::cout << MAGENTA << "  [PM from " << sender << "] " << text << RESET;
                    }
                    break;
                }

                case MessageType::USER_LIST: {
                    std::cout << CYAN << "  ── Online Users ──\n";
                    auto users = protocol::splitString(msg.field(1), ',');
                    for (const auto& u : users) {
                        std::cout << CYAN << "    • " << u;
                        if (u == username_) std::cout << " (you)";
                        std::cout << "\n";
                    }
                    std::cout << RESET;
                    break;
                }

                case MessageType::ROOM_LIST: {
                    std::cout << CYAN << "  ── Active Rooms ──\n";
                    auto rooms = protocol::splitString(msg.field(1), ',');
                    if (rooms.empty() || msg.field(1) == "(no active rooms)") {
                        std::cout << CYAN << "    (none)\n";
                    } else {
                        for (const auto& r : rooms) {
                            std::cout << CYAN << "    # " << r << "\n";
                        }
                    }
                    std::cout << RESET;
                    break;
                }

                case MessageType::LOGIN_OK:
                case MessageType::LOGIN_FAIL:
                    // Handled synchronously in login() — ignore here
                    break;

                default:
                    std::cout << WHITE << "  [?] " << msg.field(0) << RESET;
                    break;
            }

            std::cout << "\n";
            // Reprint the input prompt
            if (current_room_.empty()) {
                std::cout << BOLD << username_ << "> " << RESET << std::flush;
            } else {
                std::cout << BOLD << "[" << current_room_ << "] " << username_ << "> "
                          << RESET << std::flush;
            }
        }
    });

    receiver.detach(); // runs independently of main thread
}

// ---------------------------------------------------------------------------
// inputLoop — main thread reads stdin
// ---------------------------------------------------------------------------
void ChatClient::inputLoop() {
    printBanner();

    std::string line;
    while (running_) {
        // Print prompt
        if (current_room_.empty()) {
            std::cout << BOLD << username_ << "> " << RESET << std::flush;
        } else {
            std::cout << BOLD << "[" << current_room_ << "] " << username_ << "> "
                      << RESET << std::flush;
        }

        if (!std::getline(std::cin, line)) {
            // EOF (Ctrl+D) — treat as /quit
            cmdQuit();
            break;
        }

        // Trim leading/trailing whitespace
        auto start = line.find_first_not_of(" \t\r\n");
        auto end   = line.find_last_not_of(" \t\r\n");
        if (start == std::string::npos) continue; // blank line
        line = line.substr(start, end - start + 1);

        if (!running_) break;
        processInput(line);
    }
}

// ---------------------------------------------------------------------------
// processInput — parse commands or send message
// ---------------------------------------------------------------------------
void ChatClient::processInput(const std::string& line) {
    if (line.empty()) return;

    if (line[0] == '/') {
        // It's a command
        std::istringstream iss(line.substr(1)); // strip leading '/'
        std::string cmd;
        iss >> cmd;

        // Lowercase the command for case-insensitivity
        std::transform(cmd.begin(), cmd.end(), cmd.begin(), ::tolower);

        std::string rest;
        std::getline(iss, rest);
        if (!rest.empty() && rest[0] == ' ') rest = rest.substr(1);

        if      (cmd == "help")  cmdHelp();
        else if (cmd == "list")  cmdList();
        else if (cmd == "msg")   cmdMsg(rest);
        else if (cmd == "join")  cmdJoin(rest);
        else if (cmd == "leave") cmdLeave();
        else if (cmd == "rooms") cmdRooms();
        else if (cmd == "quit" || cmd == "exit") cmdQuit();
        else {
            std::cout << RED << "  Unknown command: /" << cmd
                      << "  (type /help)\n" << RESET;
        }
    } else {
        // Regular message — broadcast (or room if in a room)
        protocol::sendMessage(sock_fd_, MessageType::MSG, {username_, line});
        // Echo own message locally
        std::cout << "\r\033[K" << CYAN << "  [You] " << line << RESET << "\n";
    }
}

// ---------------------------------------------------------------------------
// Command implementations
// ---------------------------------------------------------------------------

void ChatClient::cmdHelp() {
    printHelp();
}

void ChatClient::cmdList() {
    protocol::sendMessage(sock_fd_, MessageType::LIST, {});
}

void ChatClient::cmdMsg(const std::string& args) {
    // Format: /msg <username> <message>
    std::istringstream iss(args);
    std::string target;
    iss >> target;
    std::string text;
    std::getline(iss, text);
    if (!text.empty() && text[0] == ' ') text = text.substr(1);

    if (target.empty() || text.empty()) {
        std::cout << RED << "  Usage: /msg <username> <message>\n" << RESET;
        return;
    }
    protocol::sendMessage(sock_fd_, MessageType::PRIVATE, {username_, target, text});
}

void ChatClient::cmdJoin(const std::string& room) {
    if (room.empty()) {
        std::cout << RED << "  Usage: /join <room_name>\n" << RESET;
        return;
    }
    // Update client-side room tracking then send to server.
    // The server will confirm with a SYSTEM message. If the server
    // rejects the join (e.g., bad room name), the prompt may briefly
    // show the wrong room — acceptable for a CLI demo. A production
    // system would wait for server acknowledgment before updating.
    current_room_ = room;
    protocol::sendMessage(sock_fd_, MessageType::JOIN, {room});
}

void ChatClient::cmdLeave() {
    if (current_room_.empty()) {
        std::cout << YELLOW << "  You are not in any room.\n" << RESET;
        return;
    }
    protocol::sendMessage(sock_fd_, MessageType::LEAVE, {});
    current_room_.clear();
}

void ChatClient::cmdRooms() {
    protocol::sendMessage(sock_fd_, MessageType::ROOMS, {});
}

void ChatClient::cmdQuit() {
    protocol::sendMessage(sock_fd_, MessageType::QUIT, {username_});
    running_ = false;
    std::cout << YELLOW << "\n  Goodbye!\n" << RESET;
}

// ---------------------------------------------------------------------------
// Display helpers
// ---------------------------------------------------------------------------

void ChatClient::printBanner() {
    std::cout << "\n"
              << BOLD << CYAN
              << "  ╔═══════════════════════════════════════════╗\n"
              << "  ║    Encrypted Async Chat Client v1.0       ║\n"
              << "  ║    AES-256-CBC  •  TCP  •  select()        ║\n"
              << "  ╚═══════════════════════════════════════════╝\n"
              << RESET << "\n"
              << YELLOW << "  Type /help to see available commands.\n\n" << RESET;
}

void ChatClient::printHelp() {
    std::cout << "\n"
              << BOLD << "  ╔══════════════ COMMANDS ══════════════╗\n" << RESET
              << "  " << CYAN  << "/help" << RESET  << "               — show this menu\n"
              << "  " << CYAN  << "/list" << RESET  << "               — list online users\n"
              << "  " << CYAN  << "/rooms" << RESET << "              — list active chat rooms\n"
              << "  " << CYAN  << "/join <room>" << RESET << "        — join a chat room\n"
              << "  " << CYAN  << "/leave" << RESET << "              — leave current room\n"
              << "  " << CYAN  << "/msg <user> <text>" << RESET << "  — private message\n"
              << "  " << CYAN  << "/quit" << RESET  << "               — disconnect\n"
              << "  " << GREEN << "<message>" << RESET << "           — broadcast to room/global\n"
              << "\n";
}

// ---------------------------------------------------------------------------
// main()
// ---------------------------------------------------------------------------
int main(int argc, char* argv[]) {
    if (argc < 4) {
        std::cerr << "Usage: " << argv[0] << " <host> <port> <username>\n"
                  << "Example: " << argv[0] << " 127.0.0.1 8080 alice\n";
        return 1;
    }

    const std::string host     = argv[1];
    const int         port     = std::stoi(argv[2]);
    const std::string username = argv[3];

    // Validate username length
    if (username.size() > 20 || username.empty()) {
        std::cerr << RED << "[✗] Username must be 1-20 characters.\n" << RESET;
        return 1;
    }

    try {
        ChatClient client;
        client.connectToServer(host, port);

        // Read and discard any initial SYSTEM welcome from server before login
        // (handled inside login() gracefully)

        if (!client.login(username)) {
            std::cerr << RED << "[✗] Login failed. Exiting.\n" << RESET;
            return 1;
        }

        client.startReceiver();
        client.inputLoop();

    } catch (const std::exception& e) {
        std::cerr << RED << "[FATAL] " << e.what() << RESET << "\n";
        return 1;
    }

    return 0;
}
