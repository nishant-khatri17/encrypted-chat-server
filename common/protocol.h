#pragma once
// =============================================================================
// protocol.h — Chat Protocol Definition
// =============================================================================
//
// WIRE FORMAT
// -----------
// All messages are encrypted AES-256-CBC payloads preceded by a 4-byte
// big-endian length header (unencrypted). This framing solves the TCP
// "message boundary" problem — TCP is a stream protocol with no concept
// of discrete messages.
//
//   ┌──────────────┬──────────────────────────────────────┐
//   │  4-byte len  │  Encrypted payload (variable length) │
//   └──────────────┴──────────────────────────────────────┘
//
// MESSAGE FORMAT (after decryption)
// ----------------------------------
// All messages are UTF-8 text, fields separated by '|' (pipe).
//
//   TYPE|field1|field2|...
//
// Example messages:
//   LOGIN|alice
//   LOGIN_OK|alice
//   LOGIN_FAIL|Username already taken
//   MSG|alice|Hello everyone!
//   PRIVATE|alice|bob|Hey Bob, what's up?
//   JOIN|room1
//   LEAVE
//   ROOMS
//   ROOM_LIST|room1,room2,lobby
//   LIST
//   USER_LIST|alice,bob,charlie
//   SYSTEM|alice has joined the chat
//   QUIT
//
// =============================================================================

#include <string>
#include <vector>
#include <unordered_map>

// ---------------------------------------------------------------------------
// Message Type Enum
// ---------------------------------------------------------------------------
enum class MessageType {
    // Client → Server
    LOGIN,          // LOGIN|<username>
    MSG,            // MSG|<sender>|<text>
    PRIVATE,        // PRIVATE|<sender>|<target>|<text>
    JOIN,           // JOIN|<room>
    LEAVE,          // LEAVE
    LIST,           // LIST  (request user list)
    ROOMS,          // ROOMS (request room list)
    QUIT,           // QUIT

    // Server → Client
    LOGIN_OK,       // LOGIN_OK|<username>
    LOGIN_FAIL,     // LOGIN_FAIL|<reason>
    ROOM_LIST,      // ROOM_LIST|<room1>,<room2>,...
    USER_LIST,      // USER_LIST|<user1>,<user2>,...
    SYSTEM,         // SYSTEM|<info_message>

    UNKNOWN         // Parse error fallback
};

// ---------------------------------------------------------------------------
// Message Struct
// ---------------------------------------------------------------------------
struct Message {
    MessageType            type   = MessageType::UNKNOWN;
    std::vector<std::string> fields; // fields[0] = raw type string, [1..n] = payload fields

    // Convenience: access field by index (0-based, 0 = type string)
    const std::string& field(size_t idx) const;
    bool hasField(size_t idx) const;
};

// ---------------------------------------------------------------------------
// Protocol Utilities
// ---------------------------------------------------------------------------
namespace protocol {

/**
 * Serializes a Message back to its pipe-delimited string form.
 * Example: { LOGIN, {"alice"} } → "LOGIN|alice"
 */
std::string serialize(MessageType type, const std::vector<std::string>& fields);

/**
 * Parses a raw pipe-delimited string into a Message struct.
 * Returns UNKNOWN type on parse failure.
 */
Message parse(const std::string& raw);

/**
 * Converts a MessageType enum to its string representation.
 */
std::string typeToString(MessageType type);

/**
 * Converts a string to its MessageType enum value.
 */
MessageType stringToType(const std::string& s);

// ---------------------------------------------------------------------------
// Network I/O — Length-Prefixed Framing
// ---------------------------------------------------------------------------

/**
 * Sends a message over a socket with length-prefixed framing + encryption.
 *
 * Internally:
 *   1. Serializes fields to "TYPE|f1|f2|..."
 *   2. Encrypts with AES-256-CBC
 *   3. Prepends 4-byte big-endian length
 *   4. Calls send() in a loop until all bytes are sent
 *
 * @param sockfd   Connected TCP socket file descriptor
 * @param type     Message type
 * @param fields   Message fields (excluding type string)
 * @return         true on success, false on socket error
 */
bool sendMessage(int sockfd, MessageType type, const std::vector<std::string>& fields);

/**
 * Receives one complete message from a socket.
 *
 * Internally:
 *   1. Reads 4-byte length header
 *   2. Reads exactly that many bytes (encrypted payload)
 *   3. Decrypts
 *   4. Parses into Message struct
 *
 * @param sockfd   Connected TCP socket file descriptor
 * @return         Parsed Message struct; type == UNKNOWN on error/disconnect
 */
Message recvMessage(int sockfd);

/**
 * Raw send that works with already-serialized + encrypted data.
 * Used internally; exposed for server's select() loop.
 */
bool sendRaw(int sockfd, const std::string& plaintext);

/**
 * Splits a string by a delimiter character.
 */
std::vector<std::string> splitString(const std::string& s, char delim);

} // namespace protocol
