#pragma once
// =============================================================================
// client_manager.h — Connected Client Tracking
// =============================================================================
// Maintains a registry of all connected clients, keyed by socket fd.
// Provides lookup by fd or by username, and user enumeration.
// =============================================================================

#include <string>
#include <unordered_map>
#include <vector>
#include <optional>

// ---------------------------------------------------------------------------
// ClientInfo — represents one connected client
// ---------------------------------------------------------------------------
struct ClientInfo {
    int         socket_fd    = -1;      // TCP socket file descriptor
    std::string username;               // empty until LOGIN received
    std::string current_room;           // empty if not in any room
    bool        authenticated = false;  // true after successful LOGIN

    // Convenience: is the client inside a chat room?
    bool inRoom() const { return !current_room.empty(); }
};

// ---------------------------------------------------------------------------
// ClientManager
// ---------------------------------------------------------------------------
class ClientManager {
public:
    ClientManager()  = default;
    ~ClientManager() = default;

    // --- Lifecycle ---

    /**
     * Registers a new socket fd (before login).
     * Creates a ClientInfo with socket_fd set, username empty.
     */
    void addClient(int fd);

    /**
     * Removes a client by fd. No-op if fd is unknown.
     */
    void removeClient(int fd);

    // --- Authentication ---

    /**
     * Sets the username for an authenticated client.
     * Marks authenticated = true.
     * @return false if username is already taken by another client
     */
    bool setUsername(int fd, const std::string& username);

    /**
     * Checks if a username is already in use (case-sensitive).
     */
    bool isUsernameTaken(const std::string& username) const;

    // --- Lookup ---

    /**
     * Returns pointer to ClientInfo for a given fd, or nullptr.
     */
    ClientInfo* getByFd(int fd);
    const ClientInfo* getByFd(int fd) const;

    /**
     * Returns pointer to ClientInfo for a given username, or nullptr.
     */
    ClientInfo* getByUsername(const std::string& username);

    /**
     * Returns the socket fd of a user by username, or -1 if not found.
     */
    int getFdByUsername(const std::string& username) const;

    // --- Room Management Integration ---

    /**
     * Updates the current_room field for a client.
     */
    void setRoom(int fd, const std::string& room);

    /**
     * Clears the current_room for a client (they left a room).
     */
    void clearRoom(int fd);

    // --- Enumeration ---

    /**
     * Returns all authenticated usernames.
     */
    std::vector<std::string> getAllUsernames() const;

    /**
     * Returns all socket fds (authenticated and unauthenticated).
     */
    std::vector<int> getAllFds() const;

    /**
     * Returns all authenticated socket fds.
     */
    std::vector<int> getAuthenticatedFds() const;

    /**
     * Returns count of currently connected (authenticated) clients.
     */
    size_t authenticatedCount() const;

    /**
     * Total connections (including pre-login).
     */
    size_t totalCount() const;

private:
    // Primary storage: socket_fd → ClientInfo
    std::unordered_map<int, ClientInfo> clients_;

    // Reverse index: username → socket_fd (for O(1) username lookup)
    std::unordered_map<std::string, int> usernameToFd_;
};
