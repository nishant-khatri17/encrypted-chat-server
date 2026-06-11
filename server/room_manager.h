#pragma once
// =============================================================================
// room_manager.h — Chat Room Management
// =============================================================================
// Manages a dynamic set of chat rooms.
// Each room is a named group of socket fds.
// Rooms are auto-created on first join and auto-destroyed when empty.
// =============================================================================

#include <string>
#include <vector>
#include <set>
#include <unordered_map>
#include <functional>

// ---------------------------------------------------------------------------
// RoomManager
// ---------------------------------------------------------------------------
class RoomManager {
public:
    RoomManager()  = default;
    ~RoomManager() = default;

    // --- Room Membership ---

    /**
     * Adds a client (by fd) to a room.
     * Creates the room if it doesn't exist.
     * @param fd         Client socket fd
     * @param room_name  Room to join
     */
    void joinRoom(int fd, const std::string& room_name);

    /**
     * Removes a client from their current room.
     * Deletes the room if it becomes empty.
     * @param fd        Client socket fd
     * @param room_name The room to leave (must match current room)
     */
    void leaveRoom(int fd, const std::string& room_name);

    /**
     * Removes a client from ALL rooms (called on disconnect).
     */
    void removeClientFromAllRooms(int fd);

    // --- Queries ---

    /**
     * Returns all fds in a given room.
     * Returns empty set if room doesn't exist.
     */
    std::set<int> getRoomMembers(const std::string& room_name) const;

    /**
     * Returns names of all active (non-empty) rooms.
     */
    std::vector<std::string> getAllRooms() const;

    /**
     * Returns true if the room exists.
     */
    bool roomExists(const std::string& room_name) const;

    /**
     * Returns the number of members in a room.
     */
    size_t roomSize(const std::string& room_name) const;

    /**
     * Returns true if the client is in the specified room.
     */
    bool isInRoom(int fd, const std::string& room_name) const;

    // --- Broadcast ---

    /**
     * Iterates over all fds in a room, calling callback for each.
     * Optionally excludes a specific fd (e.g., the sender).
     *
     * @param room_name   Target room
     * @param callback    Function called with each member fd
     * @param exclude_fd  fd to skip (-1 = exclude nobody)
     */
    void forEachMember(const std::string& room_name,
                       const std::function<void(int)>& callback,
                       int exclude_fd = -1) const;

    /**
     * Returns total number of active rooms.
     */
    size_t roomCount() const { return rooms_.size(); }

private:
    // room_name → set of socket fds in that room
    std::unordered_map<std::string, std::set<int>> rooms_;
};
