# 🔐 encrypted-chat-server

> A **production-style, multi-client encrypted chat server** written in **C++17** — built from scratch using raw POSIX TCP sockets, a `select()`-based async I/O event loop, and **AES-256-CBC** encryption via OpenSSL.

<p align="center">
  <img src="https://img.shields.io/badge/Language-C%2B%2B17-blue?style=for-the-badge&logo=c%2B%2B" />
  <img src="https://img.shields.io/badge/Encryption-AES--256--CBC-green?style=for-the-badge&logo=openssl" />
  <img src="https://img.shields.io/badge/I%2FO%20Model-select()-orange?style=for-the-badge" />
  <img src="https://img.shields.io/badge/Platform-Linux%20%7C%20macOS-lightgrey?style=for-the-badge" />
  <img src="https://img.shields.io/badge/Build-GNU%20Make-yellow?style=for-the-badge" />
</p>

---

## ✨ What This Is

This project is a fully functional **terminal-based chat system** that demonstrates deep systems programming and OS fundamentals:

- **Server** — single-threaded, handles unlimited clients via `select()` I/O multiplexing (no thread-per-client)
- **Client** — dual-threaded: one thread reads stdin, one receives messages from the server concurrently
- **Encryption** — every byte on the wire is AES-256-CBC encrypted before transmission; nothing travels in plaintext
- **Protocol** — custom length-prefixed, pipe-delimited wire format over TCP

---

## 🧠 OS & Systems Concepts Demonstrated

| Concept | Implementation |
|---|---|
| **I/O Multiplexing** | `select()` event loop — one thread manages all connected sockets via `fd_set` |
| **TCP Socket Programming** | `socket()`, `bind()`, `listen()`, `accept()`, `connect()`, `send()`, `recv()` |
| **TCP Stream Framing** | 4-byte big-endian length prefix solves TCP's stream boundary problem |
| **Multi-threading** | `std::thread` + `std::atomic<bool>` for safe cross-thread signalling |
| **Signal Handling** | `SIGINT`/`SIGTERM` → graceful shutdown; `SIGPIPE` → suppressed on client |
| **AES-256-CBC Encryption** | OpenSSL EVP API with SHA-256 key derivation; RAII context management |
| **RAII** | `unique_ptr<EVP_CIPHER_CTX>` with custom deleter — zero OpenSSL memory leaks |
| **`SO_REUSEADDR`** | Enables instant server restart without `TIME_WAIT` port blocking |
| **`getaddrinfo()`** | Client resolves hostnames and IPs — not just hardcoded addresses |

---

## 🗂 Project Structure

```
encrypted-chat-server/
├── common/
│   ├── encryption.h / .cpp   ← AES-256-CBC via OpenSSL EVP API
│   └── protocol.h / .cpp     ← framing, serialization, send/recv
├── server/
│   ├── server.h / .cpp       ← select() event loop + command dispatch
│   ├── client_manager.h/.cpp ← O(1) client registry (fd ↔ username)
│   └── room_manager.h / .cpp ← auto-lifecycle chat rooms
├── client/
│   └── client.h / .cpp       ← dual-threaded client + input loop
└── Makefile                  ← cross-platform build (Linux + macOS)
```

---

## 🚀 Quick Start

### Prerequisites

**macOS:**
```bash
brew install openssl
# Makefile auto-detects Homebrew OpenSSL — nothing else needed
```

**Linux / WSL (Ubuntu/Debian):**
```bash
sudo apt-get install g++ make libssl-dev
```

### Build

```bash
git clone https://github.com/nishant-khatri17/encrypted-chat-server.git
cd encrypted-chat-server
make all
# → bin/server  and  bin/client
```

### Run

Open **3 terminals**:

```bash
# Terminal 1 — start the server
make run-server

# Terminal 2 — connect as alice
make run-client CLIENT_USER=alice

# Terminal 3 — connect as bob
make run-client CLIENT_USER=bob
```

Or run manually:
```bash
./bin/server 9090
./bin/client 127.0.0.1 9090 alice
./bin/client 127.0.0.1 9090 bob
```

---

## 💬 Commands

| Command | Description |
|---|---|
| `<message>` | Broadcast to global chat (or current room if in one) |
| `/list` | Show all online users |
| `/rooms` | List all active chat rooms |
| `/join <room>` | Join (or create) a named chat room |
| `/leave` | Leave the current room |
| `/msg <user> <text>` | Send an encrypted private message |
| `/help` | Show command reference |
| `/quit` | Disconnect gracefully |

---

## 📡 Wire Protocol

```
┌──────────────────────┬─────────────────────────────────────────┐
│   4-byte length      │   AES-256-CBC encrypted payload         │
│   (big-endian,       │   Decrypted form: TYPE|field1|field2    │
│    unencrypted)      │                                         │
└──────────────────────┴─────────────────────────────────────────┘
```

Example decrypted messages:
```
LOGIN|alice
LOGIN_OK|alice
MSG|alice|Hello everyone!
PRIVATE|alice|bob|Hey, this is encrypted
JOIN|general
ROOM_LIST|general(3),random(1)
SYSTEM|🟢 bob has joined the chat!
```

---

## 🏗 Architecture

### Server — `select()` Event Loop

```
1. socket() → bind() → listen()        (setup)
2. FD_SET(listener_fd, master_set)

loop:
  read_fds = copy(master_set)           ← select() needs a fresh copy each iteration
  select(fd_max+1, &read_fds, ...)      ← blocks until any fd is readable

  for fd in 0..fd_max:
    if fd == listener → accept() new client, add to master_set
    else              → recvMessage(fd) → decrypt → parse → dispatch()
    if disconnect     → close(fd), FD_CLR(fd, master_set), recalc fd_max
```

**Why `select()` over thread-per-client?**  
Each OS thread costs ~1–8 MB of stack + context-switch overhead. `select()` handles all clients in one thread using readiness notifications. For 10k+ clients, `epoll()` (Linux) is the production upgrade — O(1) per event vs `select()`'s O(n).

### Client — Dual-Thread Model

```
Main Thread (stdin)          │   Receiver Thread (socket)
─────────────────────────────┼──────────────────────────────
getline(cin, line)           │   recvMessage(sock_fd)
parse /command or text       │   decrypt + parse message
sendMessage(sock_fd, ...)    │   print with ANSI colors
echo own message locally     │   reprint input prompt
                             │   (loops until disconnect)
```

`std::atomic<bool> running_` ensures safe termination across threads — no mutex needed because the two threads never write to the same resource simultaneously.

### Encryption Pipeline

```
Plaintext:  "MSG|alice|Hello Bob!"
     │
     ▼  Key = SHA256(SHARED_PASSPHRASE)   →  32 bytes
        IV  = SHA256("IV:" + PASSPHRASE)  →  first 16 bytes
        Algorithm: AES-256-CBC + PKCS7 padding (via OpenSSL EVP)
     │
     ▼
Ciphertext: binary blob (multiple of 16 bytes)
     │
     ▼  prepend 4-byte big-endian length
     ▼  send over TCP
```

> **Security note:** This project uses a hardcoded shared passphrase for demonstration. A production system would use TLS (`SSL_CTX`) or Diffie-Hellman key exchange for per-session keys and a random per-message IV.

---

## 🖥 Example Output

**Server:**
```
╔══════════════════════════════════════╗
║   Encrypted Async Chat Server v1.0   ║
╚══════════════════════════════════════╝
[SERVER] Listening on port 9090

[+] New connection: fd=4 from 127.0.0.1:54110
[LOGIN] alice (fd=4)
[+] New connection: fd=5 from 127.0.0.1:54111
[LOGIN] bob (fd=5)
[MSG] alice: Hey everyone!
[PM] alice → bob: private message here
[JOIN] bob → room:general
[JOIN] alice → room:general
[ROOM:general] alice: room-only message
[-] bob disconnected
```

**Client (alice):**
```
  ╔═══════════════════════════════════════════╗
  ║    Encrypted Async Chat Client v1.0       ║
  ║    AES-256-CBC  •  TCP  •  select()       ║
  ╚═══════════════════════════════════════════╝

alice> Hey everyone!
  [You] Hey everyone!
  [SERVER] 🟢 bob has joined the chat!
alice> /msg bob hey bob, this is private!
  [PM → bob] hey bob, this is private!
alice> /join general
  [SERVER] You joined room: general (2 members)
[general] alice> only room members see this
  [You] only room members see this
[general] alice> /leave
  [SERVER] You left room: general
alice> /quit
  Goodbye!
```

---

## 🛠 Makefile Reference

```bash
make all                                          # build server + client
make server                                       # server binary only
make client                                       # client binary only
make clean                                        # remove bin/ and logs
make run-server SERVER_PORT=9090                  # start server on custom port
make run-client CLIENT_HOST=10.0.0.1 \
                CLIENT_PORT=9090 \
                CLIENT_USER=charlie               # connect with custom args
```

---

## 📄 License

MIT — free to use, study, and extend.
