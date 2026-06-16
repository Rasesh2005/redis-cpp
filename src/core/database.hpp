#pragma once
#include <string>
#include <chrono>
#include <vector>
#include <unordered_map>
#include <deque>
#include <queue>
#include <mutex>
#include <shared_mutex>
#include <condition_variable>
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
    std::shared_mutex variables_mutex;

    std::unordered_map<std::string, std::deque<std::string>> lists;
    std::shared_mutex lists_mutex;

    std::map<std::string, std::vector<Stream>> streams;
    std::shared_mutex streams_mutex;
    std::condition_variable_any streams_cv;

    // Blocking operations
    std::unordered_map<std::string, std::queue<std::pair<Clock::time_point, int>>> blocks;
    std::set<std::pair<Clock::time_point, int>> blocked_clients;
    std::mutex blocks_mutex;
    std::condition_variable blocks_cv;

    std::unordered_map<std::string, std::queue<BlockedXRead>> blocked_xread;
    std::mutex blocked_xread_mutex;

    // Pub/Sub 
    std::unordered_map<std::string, std::set<int>> channels;
    std::unordered_map<int, std::set<std::string>> client_subscriptions;
    std::shared_mutex pubsub_mutex;

    // Sorted Sets
    std::unordered_map<std::string, SortedSet> zsets;
    std::shared_mutex zsets_mutex;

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
