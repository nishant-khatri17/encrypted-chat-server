// =============================================================================
// client_manager.cpp — Connected Client Tracking Implementation
// =============================================================================
#include "client_manager.h"

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

void ClientManager::addClient(int fd) {
    ClientInfo info;
    info.socket_fd     = fd;
    info.authenticated = false;
    clients_[fd]       = info;
}

void ClientManager::removeClient(int fd) {
    auto it = clients_.find(fd);
    if (it == clients_.end()) return;

    // Remove from reverse index if the client had a username
    if (!it->second.username.empty()) {
        usernameToFd_.erase(it->second.username);
    }
    clients_.erase(it);
}

// ---------------------------------------------------------------------------
// Authentication
// ---------------------------------------------------------------------------

bool ClientManager::setUsername(int fd, const std::string& username) {
    // Reject if username already taken by a different socket
    if (isUsernameTaken(username)) return false;

    auto it = clients_.find(fd);
    if (it == clients_.end()) return false;

    it->second.username      = username;
    it->second.authenticated = true;
    usernameToFd_[username]  = fd;
    return true;
}

bool ClientManager::isUsernameTaken(const std::string& username) const {
    return usernameToFd_.count(username) > 0;
}

// ---------------------------------------------------------------------------
// Lookup
// ---------------------------------------------------------------------------

ClientInfo* ClientManager::getByFd(int fd) {
    auto it = clients_.find(fd);
    return (it != clients_.end()) ? &it->second : nullptr;
}

const ClientInfo* ClientManager::getByFd(int fd) const {
    auto it = clients_.find(fd);
    return (it != clients_.end()) ? &it->second : nullptr;
}

ClientInfo* ClientManager::getByUsername(const std::string& username) {
    auto it = usernameToFd_.find(username);
    if (it == usernameToFd_.end()) return nullptr;
    return getByFd(it->second);
}

int ClientManager::getFdByUsername(const std::string& username) const {
    auto it = usernameToFd_.find(username);
    return (it != usernameToFd_.end()) ? it->second : -1;
}

// ---------------------------------------------------------------------------
// Room Management Integration
// ---------------------------------------------------------------------------

void ClientManager::setRoom(int fd, const std::string& room) {
    auto* client = getByFd(fd);
    if (client) client->current_room = room;
}

void ClientManager::clearRoom(int fd) {
    auto* client = getByFd(fd);
    if (client) client->current_room.clear();
}

// ---------------------------------------------------------------------------
// Enumeration
// ---------------------------------------------------------------------------

std::vector<std::string> ClientManager::getAllUsernames() const {
    std::vector<std::string> names;
    names.reserve(clients_.size());
    for (const auto& [fd, info] : clients_) {
        if (info.authenticated) names.push_back(info.username);
    }
    return names;
}

std::vector<int> ClientManager::getAllFds() const {
    std::vector<int> fds;
    fds.reserve(clients_.size());
    for (const auto& [fd, _] : clients_) {
        fds.push_back(fd);
    }
    return fds;
}

std::vector<int> ClientManager::getAuthenticatedFds() const {
    std::vector<int> fds;
    for (const auto& [fd, info] : clients_) {
        if (info.authenticated) fds.push_back(fd);
    }
    return fds;
}

size_t ClientManager::authenticatedCount() const {
    size_t count = 0;
    for (const auto& [fd, info] : clients_) {
        if (info.authenticated) ++count;
    }
    return count;
}

size_t ClientManager::totalCount() const {
    return clients_.size();
}
