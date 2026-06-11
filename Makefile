# =============================================================================
# Makefile — Encrypted Async CLI Chat System
# =============================================================================
#
# Targets:
#   make / make all     — build server and client
#   make server         — build server only
#   make client         — build client only
#   make clean          — remove build artifacts
#   make run-server     — build + start server on default port 8080
#   make run-client     — build + start client (HOST/PORT/USER overridable)
#
# Prerequisites (Linux / macOS):
#   sudo apt-get install libssl-dev   # Debian/Ubuntu
#   brew install openssl              # macOS (then set OPENSSL_PREFIX below)
#
# macOS OpenSSL note:
#   Homebrew installs OpenSSL to /usr/local/opt/openssl or /opt/homebrew/opt/openssl
#   Set: OPENSSL_PREFIX = /opt/homebrew/opt/openssl
# =============================================================================

CXX      := g++
CXXFLAGS := -std=c++17 -Wall -Wextra -Wpedantic -pthread
LDFLAGS  := -lssl -lcrypto -pthread

# Detect macOS and add Homebrew OpenSSL paths
UNAME := $(shell uname)
ifeq ($(UNAME), Darwin)
    OPENSSL_PREFIX := $(shell brew --prefix openssl 2>/dev/null || echo /usr/local/opt/openssl)
    CXXFLAGS += -I$(OPENSSL_PREFIX)/include
    LDFLAGS  := -L$(OPENSSL_PREFIX)/lib $(LDFLAGS)
endif

# ---------------------------------------------------------------------------
# Directories
# ---------------------------------------------------------------------------
BIN_DIR    := bin
COMMON_DIR := common
SERVER_DIR := server
CLIENT_DIR := client

# ---------------------------------------------------------------------------
# Source files
# ---------------------------------------------------------------------------
COMMON_SRCS := $(COMMON_DIR)/encryption.cpp \
               $(COMMON_DIR)/protocol.cpp

SERVER_SRCS := $(SERVER_DIR)/server.cpp \
               $(SERVER_DIR)/client_manager.cpp \
               $(SERVER_DIR)/room_manager.cpp \
               $(COMMON_SRCS)

CLIENT_SRCS := $(CLIENT_DIR)/client.cpp \
               $(COMMON_SRCS)

# ---------------------------------------------------------------------------
# Targets
# ---------------------------------------------------------------------------
.PHONY: all server client clean run-server run-client

all: $(BIN_DIR)/server $(BIN_DIR)/client

# Create bin/ directory if missing
$(BIN_DIR):
	@mkdir -p $(BIN_DIR)

# Build server binary
$(BIN_DIR)/server: $(SERVER_SRCS) | $(BIN_DIR)
	@echo "\033[36m[BUILD]\033[0m Compiling server..."
	$(CXX) $(CXXFLAGS) -I. $(SERVER_SRCS) -o $@ $(LDFLAGS)
	@echo "\033[32m[OK]\033[0m  bin/server"

# Build client binary
$(BIN_DIR)/client: $(CLIENT_SRCS) | $(BIN_DIR)
	@echo "\033[36m[BUILD]\033[0m Compiling client..."
	$(CXX) $(CXXFLAGS) -I. $(CLIENT_SRCS) -o $@ $(LDFLAGS)
	@echo "\033[32m[OK]\033[0m  bin/client"

server: $(BIN_DIR)/server

client: $(BIN_DIR)/client

# ---------------------------------------------------------------------------
# Run helpers
# ---------------------------------------------------------------------------
SERVER_PORT ?= 9090
CLIENT_HOST ?= 127.0.0.1
CLIENT_PORT ?= 9090
CLIENT_USER ?= alice

run-server: $(BIN_DIR)/server
	@echo "\033[32m[RUN]\033[0m  Starting server on port $(SERVER_PORT)..."
	./$(BIN_DIR)/server $(SERVER_PORT)

run-client: $(BIN_DIR)/client
	@echo "\033[32m[RUN]\033[0m  Connecting as $(CLIENT_USER)..."
	./$(BIN_DIR)/client $(CLIENT_HOST) $(CLIENT_PORT) $(CLIENT_USER)

# ---------------------------------------------------------------------------
# Clean
# ---------------------------------------------------------------------------
clean:
	@echo "\033[33m[CLEAN]\033[0m Removing build artifacts..."
	rm -rf $(BIN_DIR) chat_server.log
	@echo "\033[32m[OK]\033[0m  Clean complete."
