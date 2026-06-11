#pragma once
// =============================================================================
// client.h — ChatClient Class Declaration
// =============================================================================
//
// THREADING MODEL (client side):
//   The client uses TWO threads to allow simultaneous send and receive:
//
//   Thread 1 — Input Loop (main thread):
//     Reads stdin line by line → parses /commands or sends MSG
//
//   Thread 2 — Receiver Thread (detached std::thread):
//     Blocks on recvMessage() → prints incoming messages to stdout
//
// Both threads share `sock_fd_` and `running_`. The receiver thread never
// writes to the socket (read-only access), so no mutex is needed for I/O.
// The `running_` flag uses std::atomic<bool> for safe cross-thread access.
//
// =============================================================================

#include <string>
#include <atomic>

class ChatClient {
public:
    ChatClient() = default;
    ~ChatClient();

    /**
     * Connects to the server at host:port.
     * @throws std::runtime_error on failure
     */
    void connectToServer(const std::string& host, int port);

    /**
     * Performs the LOGIN handshake with the server.
     * @return true if login was accepted
     */
    bool login(const std::string& username);

    /**
     * Launches the receiver thread (runs until disconnected).
     */
    void startReceiver();

    /**
     * Starts the blocking input loop (call from main thread).
     * Returns when the user types /quit or the connection is lost.
     */
    void inputLoop();

private:
    // --- Input Processing ---
    void processInput(const std::string& line);

    // --- Commands ---
    void cmdHelp();
    void cmdList();
    void cmdMsg(const std::string& args);
    void cmdJoin(const std::string& room);
    void cmdLeave();
    void cmdRooms();
    void cmdQuit();

    // --- Display ---
    void printBanner();
    void printHelp();

    // --- State ---
    int              sock_fd_  = -1;
    std::string      username_;
    std::string      current_room_;
    std::atomic<bool> running_{false};
};
