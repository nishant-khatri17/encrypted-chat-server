// =============================================================================
// room_manager.cpp — Chat Room Management Implementation
// =============================================================================
#include "room_manager.h"

// ---------------------------------------------------------------------------
// Room Membership
// ---------------------------------------------------------------------------

void RoomManager::joinRoom(int fd, const std::string& room_name) {
    rooms_[room_name].insert(fd);
}

void RoomManager::leaveRoom(int fd, const std::string& room_name) {
    auto it = rooms_.find(room_name);
    if (it == rooms_.end()) return;

    it->second.erase(fd);

    // Auto-delete empty rooms to keep the room list clean
    if (it->second.empty()) {
        rooms_.erase(it);
    }
}

void RoomManager::removeClientFromAllRooms(int fd) {
    // Collect rooms that become empty after removal
    std::vector<std::string> to_delete;
    for (auto& [room_name, members] : rooms_) {
        members.erase(fd);
        if (members.empty()) to_delete.push_back(room_name);
    }
    for (const auto& room : to_delete) {
        rooms_.erase(room);
    }
}

// ---------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------

std::set<int> RoomManager::getRoomMembers(const std::string& room_name) const {
    auto it = rooms_.find(room_name);
    return (it != rooms_.end()) ? it->second : std::set<int>{};
}

std::vector<std::string> RoomManager::getAllRooms() const {
    std::vector<std::string> result;
    result.reserve(rooms_.size());
    for (const auto& [name, _] : rooms_) {
        result.push_back(name);
    }
    return result;
}

bool RoomManager::roomExists(const std::string& room_name) const {
    return rooms_.count(room_name) > 0;
}

size_t RoomManager::roomSize(const std::string& room_name) const {
    auto it = rooms_.find(room_name);
    return (it != rooms_.end()) ? it->second.size() : 0;
}

bool RoomManager::isInRoom(int fd, const std::string& room_name) const {
    auto it = rooms_.find(room_name);
    if (it == rooms_.end()) return false;
    return it->second.count(fd) > 0;
}

// ---------------------------------------------------------------------------
// Broadcast helper
// ---------------------------------------------------------------------------

void RoomManager::forEachMember(const std::string& room_name,
                                const std::function<void(int)>& callback,
                                int exclude_fd) const {
    auto it = rooms_.find(room_name);
    if (it == rooms_.end()) return;

    for (int fd : it->second) {
        if (fd != exclude_fd) {
            callback(fd);
        }
    }
}
