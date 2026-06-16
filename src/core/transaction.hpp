#pragma once
#include <vector>
#include <string>
#include <unordered_map>
#include <mutex>

class Transaction {
public:
    bool multi_on = false;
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
private:
    TransactionManager() = default;
};

inline TransactionManager& g_transactions = TransactionManager::getInstance();
