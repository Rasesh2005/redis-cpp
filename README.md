# 🛠️ CodeCrafters Redis (C++23)

A high-performance, multi-threaded Redis implementation built in modern C++. This project is a modular, scalable clone of the Redis server, capable of handling complex data structures, replication, and transactions.

[![Build Status](https://img.shields.io/badge/Build-Success-success?style=for-the-badge)](https://app.codecrafters.io/users/rasesh)
[![Language](https://img.shields.io/badge/C%2B%2B-23-blue?style=for-the-badge&logo=c%2B%2B)](https://en.cppreference.com/w/cpp/23)

---

## 🚀 Features

- **⚡ Core RESP Engine**: Full support for the Redis Serialization Protocol (RESP), including simple strings, bulk strings, integers, arrays, and errors.
- **📦 Data Structures**: 
    - **Strings**: Expiration support (`EX`, `PX`), `INCR`, `GET`, `SET`.
    - **Lists**: `LPUSH`, `RPUSH`, `LPOP`, `RPOP`, `LLEN`, `LRANGE`.
    - **Streams**: `XADD` (auto-ID generation), `XRANGE`, `XREAD`.
    - **Sorted Sets**: `ZADD`, `ZRANK`, `ZRANGE`, `ZCARD`, `ZSCORE`, `ZREM` (implemented with a high-performance **Skip List**).
    - **Geospatial**: `GEOADD`, `GEOPOS`, `GEODIST`, `GEORADIUS`, `GEOSEARCH` (powered by 52-bit **Geohashing**).
- **🧵 Concurrency**: Multi-threaded client handling with fine-grained locking and thread-safe singleton storage.
- **🔄 Replication**: Master-Replica synchronization with `PSYNC`, `FULLRESYNC`, propagation and offset tracking.
- **🛒 Transactions**: Command queuing with `MULTI`, `EXEC`, and `DISCARD` support.
- **🛑 Blocking Operations**: `BLPOP` and blocking `XREAD` with timeout support.
- **⚙️ Persistence Config**: Command-line support for `--dir` and `--dbfilename` with `CONFIG GET` retrieval.
- **📢 Pub/Sub**: Real-time messaging with `SUBSCRIBE`, `UNSUBSCRIBE`, and `PUBLISH`. Supports "Subscribed Mode" context for client safety.
- **🔒 Security**: Built-in authentication via `AUTH` and access control using `ACL WHOAMI`, `ACL GETUSER`, and `ACL SETUSER`.

---

## 📂 Project Structure

The project follows a systematic, modular architecture designed for minimal compile-time dependencies and high maintainability:

```text
src/
├── core/                  # 🔥 Core state and data structures
│   ├── database.hpp       # Global thread-safe singleton database
│   ├── transaction.hpp    # Client transaction state machine
│   ├── rdb.cpp/hpp        # RDB Snapshot parsing and writing
│   ├── skiplist.hpp       # 🚀 Redis-style Skip List with Span
│   └── geohash.hpp        # 🌍 52-bit Geohash encoding/decoding & Haversine
├── commands/              # 🏗️ Command implementations
│   ├── handler.cpp/hpp    # Command registry and dispatcher
│   ├── generic.cpp        # PING, ECHO, INFO, TYPE, CONFIG
│   ├── string.cpp         # SET, GET, INCR
│   ├── list.cpp           # LPUSH, RPUSH, LPOP, etc.
│   ├── stream.cpp         # XADD, XRANGE, XREAD
│   ├── replication.cpp    # WAIT, PSYNC, REPLCONF
│   ├── pubsub.cpp         # SUBSCRIBE, PUBLISH, UNSUBSCRIBE
│   ├── zset.cpp           # ZADD, ZRANK, ZRANGE, etc.
│   └── geo.cpp            # GEOADD, GEOPOS, GEODIST, GEORADIUS
├── replication/           # 🧬 Master-Replica logic
│   ├── master.hpp         # Master propagation and state
│   └── replica.hpp        # Replica handshake and sync loop
├── protocol/              # 💬 RESP Protocol
│   ├── resp_parser.hpp    # RESP command decoding
│   └── resp_builder.hpp   # RESP response encoding
├── common/                # 🛠️ Shared Utilities
│   ├── config.hpp         # Global server configuration
│   └── utils.hpp          # String and Network helpers
└── main.cpp               # 🏁 Entry point & Server initialization
```

---

## 🛠️ Usage

### Prerequisites
- **CMake** (3.13+)
- **vcpkg** for dependency management (asio)
- **C++23** compatible compiler (e.g., GCC 14+, Clang 18+, MSVC 19.34+)

### Build and Run
The project uses `cmake` for building. You can use the provided script for a quick start:

```bash
# To run the server on default port (6379)
./your_program.sh

# To start a replica connected to a master
./your_program.sh --port 6380 --replicaof "127.0.0.1 6379"

# To specify persistence settings
./your_program.sh --dir /tmp/redis-data --dbfilename dump.rdb
```

### Developing Locally
To compile manually without the script:
```bash
cmake -B build -S .
cmake --build ./build
./build/redis
```

---

## 🧪 Testing

The implementation is verified against the [CodeCrafters Redis suite](https://codecrafters.io/challenges/redis).

```bash
codecrafters test
```

---

## 🤝 Contributing

This is a personal learning project exploring systems programming, network protocols, and multi-threaded synchronization. Feel free to explore the architecture!

> **Design Note**: The project aims for a balance between modern C++ paradigms (clean abstractions) and low-level efficiency (direct socket manipulation).
