# 🔐 Encrypted Async CLI Chat System

> A production-style, multi-client encrypted chat system built in **C++17** using POSIX TCP sockets, `select()`-based async I/O, and **AES-256-CBC** encryption via OpenSSL.

![C++17](https://img.shields.io/badge/C%2B%2B-17-blue)
![OpenSSL](https://img.shields.io/badge/Encryption-AES--256--CBC-green)
![Platform](https://img.shields.io/badge/Platform-Linux%20%7C%20macOS%20%7C%20WSL-lightgrey)
![Build](https://img.shields.io/badge/Build-GNU%20Make-yellow)

---

## 📌 Overview

This project demonstrates core systems programming concepts relevant to operating systems and computer networks:

| Concept | Implementation |
|---------|---------------|
| Socket Programming | POSIX TCP: `socket()`, `bind()`, `listen()`, `accept()`, `connect()`, `send()`, `recv()` |
| Async I/O | `select()` single-threaded event loop on server |
| Concurrency | Client uses two threads (input + receiver) |
| Encryption | AES-256-CBC via OpenSSL EVP API |
| Client-Server Architecture | One server, unlimited concurrent clients |
| Linux Systems Programming | POSIX signals, fd_set, ANSI terminal control |

---

## 🗂 Project Structure

```
os_project/
├── common/
│   ├── encryption.h      # AES-256-CBC API
│   ├── encryption.cpp    # OpenSSL EVP implementation
│   ├── protocol.h        # Message types + framing API
│   └── protocol.cpp      # Serialize / parse / send / recv
├── server/
│   ├── server.h          # ChatServer class
│   ├── server.cpp        # select() event loop + main()
│   ├── client_manager.h  # ClientInfo + ClientManager
│   ├── client_manager.cpp
│   ├── room_manager.h    # RoomManager class
│   └── room_manager.cpp
├── client/
│   ├── client.h          # ChatClient class
│   └── client.cpp        # Dual-threaded client + main()
├── Makefile
└── README.md
```

---

## 🚀 Quick Start

### Prerequisites

**Linux / WSL (Ubuntu/Debian):**
```bash
sudo apt-get update
sudo apt-get install g++ make libssl-dev
```

**macOS:**
```bash
brew install openssl
# Makefile auto-detects Homebrew OpenSSL paths
```

### Build

```bash
cd os_project
make all
# Output: bin/server  and  bin/client
```

### Run

**Terminal 1 — Start the server:**
```bash
./bin/server 8080
```

**Terminal 2 — Connect as alice:**
```bash
./bin/client 127.0.0.1 8080 alice
```

**Terminal 3 — Connect as bob:**
```bash
./bin/client 127.0.0.1 8080 bob
```

Or use the Makefile shortcuts:
```bash
make run-server
make run-client CLIENT_USER=alice
make run-client CLIENT_USER=bob
```

---

## 🖥 CLI Commands

| Command | Description |
|---------|-------------|
| `/help` | Show all available commands |
| `/list` | List all online users |
| `/rooms` | List all active chat rooms |
| `/join <room>` | Join (or create) a chat room |
| `/leave` | Leave the current room |
| `/msg <user> <text>` | Send a private message |
| `/quit` | Disconnect from server |
| `<any text>` | Broadcast message (global or to current room) |

---

## 📡 Protocol Specification

### Wire Format

All messages use **length-prefixed framing** to solve TCP's stream boundary problem:

```
┌──────────────────┬───────────────────────────────────────┐
│  4-byte length   │   Encrypted payload (AES-256-CBC)     │
│  (big-endian,    │   Decrypted form: TYPE|field1|field2  │
│  unencrypted)    │                                       │
└──────────────────┴───────────────────────────────────────┘
```

### Message Types (pipe-delimited after decryption)

| Type | Format | Direction |
|------|--------|-----------|
| `LOGIN` | `LOGIN\|<username>` | C → S |
| `LOGIN_OK` | `LOGIN_OK\|<username>` | S → C |
| `LOGIN_FAIL` | `LOGIN_FAIL\|<reason>` | S → C |
| `MSG` | `MSG\|<sender>\|<text>` | Both |
| `PRIVATE` | `PRIVATE\|<sender>\|<target>\|<text>` | Both |
| `JOIN` | `JOIN\|<room>` | C → S |
| `LEAVE` | `LEAVE` | C → S |
| `ROOMS` | `ROOMS` | C → S |
| `ROOM_LIST` | `ROOM_LIST\|<r1>,<r2>,...` | S → C |
| `LIST` | `LIST` | C → S |
| `USER_LIST` | `USER_LIST\|<u1>,<u2>,...` | S → C |
| `SYSTEM` | `SYSTEM\|<info>` | S → C |
| `QUIT` | `QUIT\|<username>` | C → S |

---

## 🏗 Architecture Deep Dive

### Server — `select()` Event Loop

```
Server starts:
  1. socket()  — create listener socket
  2. setsockopt(SO_REUSEADDR) — allow port reuse after restart
  3. bind()    — bind to 0.0.0.0:PORT
  4. listen()  — mark socket as passive (backlog=10)
  5. FD_SET(listener, master_set)
  
Main loop:
  read_fds = copy of master_set        ← select() modifies in-place
  select(fd_max+1, &read_fds, ...)     ← blocks until activity
  
  for fd in 0..fd_max:
    if fd not in read_fds: skip
    if fd == listener:
      accept() new client → add to master_set
    else:
      recv_message(fd) → decrypt → parse → dispatch()
      if disconnected: close(fd), FD_CLR(fd, master_set)
```

**Why `select()` and not threads?**
- A thread-per-client model breaks at scale (OS thread limits, context-switch overhead)
- `select()` lets one thread manage all clients via I/O readiness notifications
- `epoll()` (Linux) and `kqueue` (macOS) are modern successors — O(1) vs O(n)

### Client — Dual-Thread Model

```
Main Thread              │  Background Thread
─────────────────────────┼──────────────────────────
Read stdin line          │  recv_message(sock_fd)
Parse /command or text   │  Decrypt + parse
sendMessage(sock_fd)     │  Print colored output
Print own echo           │  Re-print input prompt
                         │  (loops forever until disconnect)
```

`std::atomic<bool> running_` ensures the receiver thread stops cleanly when `/quit` is issued.

### Encryption — AES-256-CBC

```
Plaintext: "MSG|alice|Hello Bob!"
     │
     ▼  encryptMessage()
     │  Key = SHA256("EncryptedChat_SecretKey_2024_v1!")  = 32 bytes
     │  IV  = MD5("EncryptedChat_SecretKey_2024_v1!")    = 16 bytes
     │  Algorithm: AES-256-CBC with PKCS7 padding
     ▼
Ciphertext: binary blob (variable length, multiple of 16 bytes)
     │
     ▼  4-byte length header prepended
     ▼  sent over TCP
```

> **Security note:** This demo uses a hardcoded shared passphrase. In production, use TLS (OpenSSL's `SSL_CTX`) or implement Diffie-Hellman key exchange so each session has a unique key.

---

## 📟 Example Terminal Sessions

### Server Output
```
╔══════════════════════════════════════╗
║   Encrypted Async Chat Server v1.0   ║
╚══════════════════════════════════════╝
[SERVER] Listening on port 8080

[2024-01-15 10:30:01] Server started on port 8080
[+] New connection: fd=4 from 127.0.0.1:54321
[LOGIN] alice (fd=4)
[+] New connection: fd=5 from 127.0.0.1:54322
[LOGIN] bob (fd=5)
[MSG] alice: Hello Bob!
[PM] alice → bob: Hey, want to join a room?
[JOIN] bob → room:general
[JOIN] alice → room:general
[ROOM:general] alice: This message is room-only
[-] bob disconnected
```

### Client Output (alice)
```
  ╔═══════════════════════════════════════════╗
  ║    Encrypted Async Chat Client v1.0       ║
  ║    AES-256-CBC  •  TCP  •  select()        ║
  ╚═══════════════════════════════════════════╝

  Type /help to see available commands.

alice> Hello everyone!
  [You] Hello everyone!
  [SERVER] 🟢 bob has joined the chat!
alice> /msg bob Hey Bob, private message!
  [PM → bob] Hey Bob, private message!
alice> /join general
  [SERVER] You joined room: general (2 members)
[general] alice> This is a room message
  [You] This is a room message
[general] alice> /rooms
  ── Active Rooms ──
    # general(2)
[general] alice> /leave
  [SERVER] You left room: general
alice> /quit
  Goodbye!
```

---

## 🧩 Module Explanations

### `common/encryption.{h,cpp}`
Wraps OpenSSL's EVP (envelope) API. Uses RAII (`std::unique_ptr` with custom deleter) to prevent `EVP_CIPHER_CTX` leaks. `deriveKey()` uses SHA-256 and `deriveIV()` uses MD5 to produce fixed-size binary keys from a human-readable passphrase.

### `common/protocol.{h,cpp}`
Defines `MessageType` enum, `Message` struct, and all network I/O functions. `sendRaw()` handles the full pipeline: serialize → encrypt → prepend 4-byte length → send in a loop. `recvMessage()` reverses this: read header → read payload → decrypt → parse.

### `server/client_manager.{h,cpp}`
Dual-indexed storage: `unordered_map<int, ClientInfo>` by fd and `unordered_map<string, int>` by username. Both lookups are O(1). `setUsername()` atomically updates both maps and marks the client authenticated.

### `server/room_manager.{h,cpp}`
Manages `unordered_map<string, set<int>>` (room → set of fds). `forEachMember()` takes a lambda, making broadcasting clean: `room_mgr_.forEachMember(room, [&](int fd){ sendMessage(fd, ...); })`. Empty rooms auto-delete.

### `server/server.{h,cpp}`
The heart of the system. `run()` contains the `select()` event loop. `dispatch()` routes parsed messages to typed handlers. `disconnectClient()` atomically closes the fd, removes it from `fd_set`, `ClientManager`, and `RoomManager`, and recalculates `fd_max_`.

### `client/client.{h,cpp}`
`connectToServer()` uses `getaddrinfo()` (supports hostnames, not just IPs). `startReceiver()` launches a `std::thread` that loops on `recvMessage()`. The input loop uses `\r\033[K` (ANSI escape) to erase the prompt line before printing incoming messages, then reprints the prompt — this prevents interleaved display corruption.

---

## 🏗 Build Reference

```bash
make all                              # build both binaries
make server                           # server only
make client                           # client only
make clean                            # remove bin/ and logs
make run-server SERVER_PORT=9090      # custom port
make run-client CLIENT_HOST=10.0.0.1 CLIENT_PORT=9090 CLIENT_USER=charlie
```

---

## 🔮 Future Improvements

| Feature | Description |
|---------|-------------|
| **epoll() backend** | Replace `select()` with `epoll_create()` + `epoll_wait()` for O(1) scalability to 10,000+ clients |
| **TLS** | Replace manual AES with OpenSSL's `SSL_CTX`/`SSL_accept()` — forward secrecy via DH |
| **Persistent History** | Log room messages to SQLite; replay last N messages on join |
| **File Transfer** | Add `FILE_INIT\|filename\|size` + `FILE_CHUNK\|base64data` protocol messages |
| **Heartbeat / Ping** | `PING` / `PONG` messages with 30s timeout; auto-disconnect dead clients |
| **Rate Limiting** | Token bucket per client fd; reject messages if > N/second |
| **Admin Commands** | `/kick <user>` `/ban <ip>` `/broadcast <message>` — gated behind a privileged username |
| **Message History** | Append `[HISTORY]` prefixed messages on room join |
| **Multithreaded Server** | Thread pool (e.g., N=CPU threads) + lock-free queue for high throughput |

---

## 💼 Resume Description

**Encrypted Async CLI Chat System** | C++17, OpenSSL, POSIX Sockets | *Systems Programming Project*
- Engineered a multi-client encrypted chat system using POSIX TCP sockets and a `select()`-based single-threaded async I/O event loop, eliminating the overhead of one-thread-per-client concurrency
- Implemented AES-256-CBC end-to-end encryption via OpenSSL EVP API; all messages are encrypted before transmission and decrypted on receipt using key derivation (SHA-256/MD5) from a shared passphrase
- Designed a length-prefixed binary framing protocol over TCP to reliably delimit message boundaries in a stream-oriented transport
- Built modular C++ components: `ClientManager` (dual-indexed O(1) lookups), `RoomManager` (scoped chat rooms with auto-cleanup), and a dual-threaded client (concurrent stdin input + socket receiver threads)
- Implemented full feature set: user authentication, broadcast/private messaging, dynamic chat rooms, ANSI-colored CLI, graceful disconnect handling, and file-based server event logging

---

## 🎤 Interview Questions & Answers

**Q: Why did you use `select()` instead of creating one thread per client?**
> A: Thread-per-client doesn't scale — each thread uses ~1-8 MB of stack and creates context-switch overhead. `select()` lets one thread handle hundreds of clients by registering all sockets in a bit-mask (`fd_set`) and having the OS notify us when any socket has data ready. For even better scalability, `epoll()` (Linux) is O(1) per event vs `select()`'s O(n) scan.

**Q: How does your encryption prevent replay attacks?**
> A: In this demo, it doesn't — the same static IV means identical plaintexts produce identical ciphertexts. A production system would use a random IV per message (prepended to the ciphertext) or switch to AES-GCM which provides both encryption and authentication.

**Q: What is the TCP framing problem and how did you solve it?**
> A: TCP is a byte-stream protocol with no concept of message boundaries. If you `send("hello")` followed by `send("world")`, the receiver might get `"helloworld"` in one `recv()` or `"hel"` + `"loworld"` in two. I solved this with a 4-byte length-prefix header: every message is prefixed with its encrypted length, and the receiver reads exactly that many bytes before decrypting.

**Q: How do the two client threads avoid race conditions?**
> A: The receiver thread only reads from the socket; the input thread only writes to it. Linux/macOS sockets are half-duplex safe for concurrent send/recv from different threads. The shared `running_` flag uses `std::atomic<bool>` for lock-free cross-thread visibility. No mutex is needed because there's no shared mutable state between the two threads.

**Q: What does `SO_REUSEADDR` do?**
> A: Without it, if you restart the server quickly after stopping it, `bind()` fails because the port is in `TIME_WAIT` state (the OS holds it for up to 60 seconds to absorb delayed packets from the old connection). `SO_REUSEADDR` allows binding to a port in this state, enabling immediate server restart during development.
