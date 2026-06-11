#pragma once
// =============================================================================
// server.h — ChatServer Class Declaration
// =============================================================================
#include "client_manager.h"
#include "room_manager.h"
#include "../common/protocol.h"

#include <string>
#include <fstream>
#include <sys/select.h>
#include <sys/socket.h>

class ChatServer {
public:
    explicit ChatServer(int port);
    ~ChatServer();

    void run();   // starts select() event loop
    void stop();  // graceful shutdown (called by signal handler)

private:
    void setupListenerSocket();
    void setupLogFile();

    // --- Event loop handlers ---
    void handleNewConnection();
    void handleClientData(int fd);
    void dispatch(int fd, const Message& msg);

    // --- Command handlers ---
    void handleLogin(int fd, const Message& msg);
    void handleMsg(int fd, const Message& msg);
    void handlePrivate(int fd, const Message& msg);
    void handleJoin(int fd, const Message& msg);
    void handleLeave(int fd, const Message& msg);
    void handleList(int fd, const Message& msg);
    void handleRooms(int fd, const Message& msg);
    void handleQuit(int fd);

    // --- Routing helpers ---
    void broadcastAll(MessageType type,
                      const std::vector<std::string>& fields,
                      int exclude_fd = -1);
    void broadcastRoom(const std::string& room,
                       MessageType type,
                       const std::vector<std::string>& fields,
                       int exclude_fd = -1);
    void sendSystem(int fd, const std::string& text);
    void disconnectClient(int fd, const std::string& reason = "");

    // --- Logging ---
    void logEvent(const std::string& event);

    // --- State ---
    int           port_;
    int           listener_fd_ = -1;
    bool          running_     = false;
    fd_set        master_set_;
    int           fd_max_      = 0;

    ClientManager client_mgr_;
    RoomManager   room_mgr_;
    std::ofstream log_file_;
};
