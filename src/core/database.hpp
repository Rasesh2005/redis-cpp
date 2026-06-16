#pragma once
#include <string>
#include <chrono>
#include <vector>
#include <unordered_map>
#include <deque>
#include <queue>
#include <set>
#include <map>
#include "skiplist.hpp"

using Clock = std::chrono::system_clock;
 
struct Stream {
    std::string id;
    std::vector<std::pair<std::string, std::string>> data;
};

struct BlockedXRead {
    int client_fd;
    Clock::time_point expiry;
    std::string expected_id; 
};

struct SortedSet {
    SkipList* zsl;
    std::unordered_map<std::string, double> dict;

    SortedSet() {
        zsl = zslCreate();
    }
};

class Database {
public:
    // Core memory storage
    std::unordered_map<std::string, std::pair<Clock::time_point, std::string>> variables;

    std::unordered_map<std::string, std::deque<std::string>> lists;

    std::map<std::string, std::vector<Stream>> streams;

    // Blocking operations
    std::unordered_map<std::string, std::queue<std::pair<Clock::time_point, int>>> blocks;
    std::set<std::pair<Clock::time_point, int>> blocked_clients;

    std::unordered_map<std::string, std::queue<BlockedXRead>> blocked_xread;

    // Pub/Sub 
    std::unordered_map<std::string, std::set<int>> channels;
    std::unordered_map<int, std::set<std::string>> client_subscriptions;

    // Sorted Sets
    std::unordered_map<std::string, SortedSet> zsets;

    // Singleton instance access
    static Database& getInstance() {
        static Database instance;
        return instance;
    }

private:
    Database() = default;
};

// Global shorthand
inline Database& g_db = Database::getInstance();
