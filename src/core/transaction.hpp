#pragma once
#include <vector>
#include <string>
#include <unordered_map>
#include <mutex>

class Transaction {
public:
    bool multi_on = false;
    bool dirty = false;
    std::set<std::string> watched_keys;
    std::vector<std::vector<std::string>> queued_cmd;
    int client_fd = -1;
};

class TransactionManager {
public:
    std::unordered_map<int, Transaction> client_txns;
    std::mutex txns_mutex;

    static TransactionManager& getInstance() {
        static TransactionManager instance;
        return instance;
    }

    void mark_dirty(const std::string& key) {
        std::lock_guard lock(txns_mutex);
        for (auto& [fd, txn] : client_txns) {
            if (txn.watched_keys.count(key)) {
                txn.dirty = true;
            }
        }
    }

private:
    TransactionManager() = default;
};

inline TransactionManager& g_transactions = TransactionManager::getInstance();
