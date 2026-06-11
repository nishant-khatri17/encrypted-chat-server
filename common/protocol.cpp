// =============================================================================
// protocol.cpp — Chat Protocol Implementation
// =============================================================================
#include "protocol.h"
#include "encryption.h"

#include <sstream>
#include <stdexcept>
#include <cstring>
#include <arpa/inet.h>   // htonl / ntohl
#include <sys/socket.h>
#include <unistd.h>

// ---------------------------------------------------------------------------
// Message helpers
// ---------------------------------------------------------------------------
const std::string& Message::field(size_t idx) const {
    static const std::string empty;
    return (idx < fields.size()) ? fields[idx] : empty;
}

bool Message::hasField(size_t idx) const {
    return idx < fields.size();
}

// ---------------------------------------------------------------------------
// String utilities
// ---------------------------------------------------------------------------
namespace protocol {

std::vector<std::string> splitString(const std::string& s, char delim) {
    std::vector<std::string> result;
    std::stringstream ss(s);
    std::string token;
    while (std::getline(ss, token, delim)) {
        result.push_back(token);
    }
    return result;
}

// ---------------------------------------------------------------------------
// Type <-> String mapping
// ---------------------------------------------------------------------------
static const std::unordered_map<std::string, MessageType> kStringToType = {
    {"LOGIN",       MessageType::LOGIN},
    {"MSG",         MessageType::MSG},
    {"PRIVATE",     MessageType::PRIVATE},
    {"JOIN",        MessageType::JOIN},
    {"LEAVE",       MessageType::LEAVE},
    {"LIST",        MessageType::LIST},
    {"ROOMS",       MessageType::ROOMS},
    {"QUIT",        MessageType::QUIT},
    {"LOGIN_OK",    MessageType::LOGIN_OK},
    {"LOGIN_FAIL",  MessageType::LOGIN_FAIL},
    {"ROOM_LIST",   MessageType::ROOM_LIST},
    {"USER_LIST",   MessageType::USER_LIST},
    {"SYSTEM",      MessageType::SYSTEM},
};

static const std::unordered_map<MessageType, std::string> kTypeToString = {
    {MessageType::LOGIN,      "LOGIN"},
    {MessageType::MSG,        "MSG"},
    {MessageType::PRIVATE,    "PRIVATE"},
    {MessageType::JOIN,       "JOIN"},
    {MessageType::LEAVE,      "LEAVE"},
    {MessageType::LIST,       "LIST"},
    {MessageType::ROOMS,      "ROOMS"},
    {MessageType::QUIT,       "QUIT"},
    {MessageType::LOGIN_OK,   "LOGIN_OK"},
    {MessageType::LOGIN_FAIL, "LOGIN_FAIL"},
    {MessageType::ROOM_LIST,  "ROOM_LIST"},
    {MessageType::USER_LIST,  "USER_LIST"},
    {MessageType::SYSTEM,     "SYSTEM"},
    {MessageType::UNKNOWN,    "UNKNOWN"},
};

std::string typeToString(MessageType type) {
    auto it = kTypeToString.find(type);
    return (it != kTypeToString.end()) ? it->second : "UNKNOWN";
}

MessageType stringToType(const std::string& s) {
    auto it = kStringToType.find(s);
    return (it != kStringToType.end()) ? it->second : MessageType::UNKNOWN;
}

// ---------------------------------------------------------------------------
// Serialize
// ---------------------------------------------------------------------------
std::string serialize(MessageType type, const std::vector<std::string>& fields) {
    std::string result = typeToString(type);
    for (const auto& f : fields) {
        result += '|';
        result += f;
    }
    return result;
}

// ---------------------------------------------------------------------------
// Parse
// ---------------------------------------------------------------------------
Message parse(const std::string& raw) {
    Message msg;
    if (raw.empty()) return msg; // UNKNOWN

    auto parts = splitString(raw, '|');
    if (parts.empty()) return msg;

    msg.type   = stringToType(parts[0]);
    msg.fields = parts; // fields[0] = type string, [1..n] = payload
    return msg;
}

// ---------------------------------------------------------------------------
// Low-level send/recv helpers
// ---------------------------------------------------------------------------

// Send exactly `n` bytes from buf — handles partial writes
static bool sendAll(int sockfd, const char* buf, size_t n) {
    size_t sent = 0;
    while (sent < n) {
        ssize_t ret = ::send(sockfd, buf + sent, n - sent, MSG_NOSIGNAL);
        if (ret <= 0) return false;
        sent += static_cast<size_t>(ret);
    }
    return true;
}

// Receive exactly `n` bytes into buf — handles partial reads
static bool recvAll(int sockfd, char* buf, size_t n) {
    size_t received = 0;
    while (received < n) {
        ssize_t ret = ::recv(sockfd, buf + received, n - received, 0);
        if (ret <= 0) return false; // 0 = disconnect, -1 = error
        received += static_cast<size_t>(ret);
    }
    return true;
}

// ---------------------------------------------------------------------------
// sendRaw — encrypt + length-prefix + send
// ---------------------------------------------------------------------------
bool sendRaw(int sockfd, const std::string& plaintext) {
    try {
        // 1. Encrypt
        std::string ciphertext = crypto::encryptMessage(plaintext);

        // 2. Build 4-byte big-endian length header
        uint32_t len_net = htonl(static_cast<uint32_t>(ciphertext.size()));

        // 3. Send header
        if (!sendAll(sockfd, reinterpret_cast<const char*>(&len_net), 4))
            return false;

        // 4. Send encrypted payload
        if (!sendAll(sockfd, ciphertext.data(), ciphertext.size()))
            return false;

        return true;
    } catch (const std::exception&) {
        return false; // encryption failure
    }
}

// ---------------------------------------------------------------------------
// sendMessage — serialize + encrypt + send
// ---------------------------------------------------------------------------
bool sendMessage(int sockfd, MessageType type, const std::vector<std::string>& fields) {
    return sendRaw(sockfd, serialize(type, fields));
}

// ---------------------------------------------------------------------------
// recvMessage — recv + decrypt + parse
// ---------------------------------------------------------------------------
Message recvMessage(int sockfd) {
    Message err_msg; // UNKNOWN by default

    // 1. Read 4-byte length header
    uint32_t len_net = 0;
    if (!recvAll(sockfd, reinterpret_cast<char*>(&len_net), 4))
        return err_msg;

    uint32_t payload_len = ntohl(len_net);

    // Sanity check: reject absurdly large messages (>1 MB)
    if (payload_len == 0 || payload_len > 1024 * 1024)
        return err_msg;

    // 2. Read encrypted payload
    std::string ciphertext(payload_len, '\0');
    if (!recvAll(sockfd, &ciphertext[0], payload_len))
        return err_msg;

    // 3. Decrypt
    std::string plaintext;
    try {
        plaintext = crypto::decryptMessage(ciphertext);
    } catch (const std::exception&) {
        return err_msg; // decryption failure
    }

    // 4. Parse
    return parse(plaintext);
}

} // namespace protocol
