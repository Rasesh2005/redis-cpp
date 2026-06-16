# 🎨 Architectural Design - CodeCrafters Redis (C++23)

This document outlines the architectural choices, design patterns, and engineering trade-offs made during the implementation of this Redis clone.

---

## 1. Core Architecture & Design Patterns

### **Modular Organization**
The project follows a **separation of concerns** principle:
*   **`core/`**: Manages the global state and data structures.
*   **`commands/`**: Implements individual command logic, decoupling command parsing from business logic.
*   **`protocol/`**: Handles the low-level Redis Serialization Protocol (RESP).
*   **`network/`**: Manages socket connections and client life-cycles.

**Reasoning**: This modular approach minimizes compile-time dependencies (via headers) and allows us to test command logic independently of the networking layer.

### **Singleton Database**
The `Database` class is implemented as a **Thread-Safe Singleton**.
*   **Choice**: `std::unordered_map` for key storage.
*   **Reasoning**: Provides $O(1)$ average time complexity for primary key lookups, matching Redis's core performance characteristics.

---

## 2. Concurrency & Synchronization

### **Fine-Grained Locking vs. Global Lock**
Instead of a single "Big Lock" for the entire database, we use **dedicated shared mutexes** (`std::shared_mutex`) for each data structure (Strings, Lists, Sets, Streams).
*   **Choice**: `std::shared_lock` (Reader) vs. `std::unique_lock` (Writer).
*   **Reasoning**: Allows high concurrency for read-heavy operations (`GET`, `LRANGE`, `ZRANK`) while ensuring atomicity for writes. This significantly reduces tail latency in multi-threaded environments.

---

## 3. Data Structures: Implementation Details

### **Sorted Sets (ZSET): Skip List vs. Tree vs. PBDS**

| Comparison | **`std::set` (RB-Tree)** | **PBDS Ordered Set** | **Skip List (Chosen)** |
| :--- | :--- | :--- | :--- |
| **Rank Complexity** | **$O(N)$** | $O(\log N)$ | $O(\log N)$ |
| **Portability** | High (ISO C++) | **Low (G++ only)** | High (Universal) |
| **Implementation** | Built-in | Extension | Custom |
| **Range Queries** | $O(\log N + M)$ | $O(\log N + M)$ | **Fastest** (Sequential) |

**Why Skip List over PBDS?**
1.  **Portability**: PBDS is a libstdc++ extension. It is not supported by Apple Clang (default on macOS) or MSVC. A custom Skip List works everywhere.
2.  **Multivalue Support**: Redis ZSETs require members with the same score to be ordered lexicographically. PBDS requires complex custom comparators for this, while Skip Lists handle it naturally by comparing both (score, member) at each node.
3.  **Sequential Access**: The Skip List's bottom layer is a doubly-linked list, making forward/backward range iteration (`ZRANGE`) extremely cache-efficient compared to a tree traversal.
4.  **Authenticity**: implementing a Skip List with **Span** makes this project a true high-fidelity Redis clone.

### **Geospatial (GEO): Geohashing on Sorted Sets**
*   **Concept**: Maps latitude/longitude to a 52-bit integer (Geohash).
*   **Strategy**: Interleaving bits of latitude and longitude ranges.
*   **Storage**: GEO commands are a wrapper around ZSET. The 52-bit hash is stored as the **Score**, and the location name as the **Member**.
*   **Calculations**: Implemented the **Haversine formula** to calculate great-circle distances between points on a sphere.
*   **GEOSEARCH**: Supports the modern `GEOSEARCH` command with `FROMLONLAT` and `BYRADIUS` syntax, allowing precise circular searches.
*   **Reasoning**: This allows us to reuse the logarithmic performance of the Skip List for range-based spatial queries.

### **Lists: Deque vs. Linked List**
*   **Choice**: `std::deque`.
*   **Reasoning**: While Redis uses "Quicklists" (a hybrid of linked lists and ziplists), `std::deque` in C++ provides efficient $O(1)$ operations at both ends (`LPUSH`/`RPUSH`) and better cache locality than a standard `std::list`.

---

## 4. Feature-Specific Designs

### **Replication (Master-Replica handshake)**
*   **Logic**: Implemented a state machine for replicas (`REPLCONF`, `PSYNC`) and an asynchronous propagation engine for masters.
*   **Reasoning**: Mimicking the binary RDB transfer and subsequent command propagation ensures full compatibility with standard Redis clients and replicas.

### **Pub/Sub: Asynchronous Messaging**
*   **Logic**: Added a "Subscribed Mode" filter to the connection handler.
*   **Trade-off**: When a client is in subscribed mode, the server restricts available commands to a whitelist (`SUBSCRIBE`, `UNSUBSCRIBE`, etc.).
*   **Reasoning**: This enforces the Redis protocol contract and prevents race conditions where a client might attempt to modify data while receiving async messages.

### **Blocking Operations (`BLPOP`, `XREAD BLOCK`)**
*   **Logic**: Used `std::condition_variable_any` with `shared_mutex` to allow threads to wait without holding a global lock.
*   **Reasoning**: This allows the server to scale to many blocked clients without blocking the main event loops or execution threads.

### **Security & Authentication (`AUTH`, `ACL`)**
*   **Logic**: Enforces connection-level authentication states asynchronously to avoid overhead on standard commands. Uses `crypto::sha256` for credential emulation when reporting via `ACL GETUSER`.
*   **Reasoning**: Mimicking modern Redis ACLs fulfills requirements for strict Redis clients expecting role-based boundaries globally or per-connection.

---

## 5. Protocol (RESP)

### **Recursive Descent-style Parser**
*   **Choice**: Custom `RESPParser`.
*   **Reasoning**: Rather than simple string splitting, a proper parser handles multi-line bulk strings and nested arrays correctly, preventing protocol injection vulnerabilities.

---

## 6. Summary of Trade-offs

| Feature | Chosen | Reason |
| :--- | :--- | :--- |
| **Language** | C++23 | Strong types, RAII, and modern `<chrono>` / `<mutex>` |
| **I/O Model** | Multi-threaded | Simpler code for complex blocking ops compared to pure `epoll`/`io_uring` |
| **Ranking** | Skip List | $O(\log N)$ `ZRANK` is non-negotiable for large sets |
| **Persistence** | RDB Snapshotting | Optimized for fast recovery and bulk loading |

---

> **Design Goal**: We prioritized **Clarity** and **Authenticity** (matching Redis internals) while leveraging **Modern C++ paradigms** to maintain safety and performance.
