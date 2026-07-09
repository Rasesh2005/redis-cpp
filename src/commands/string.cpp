#include "handler.hpp"
#include "../protocol/resp_builder.hpp"
#include "../core/database.hpp"
#include <chrono>
#include "../core/transaction.hpp"

namespace Commands {

std::string handle_set(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 3) return RESPBuilder::error("ERR wrong number of arguments for 'set' command");
    
    std::string key = args[1];
    std::lock_guard lock(g_db.variables_mutex);
    g_db.variables[key].second = args[2];
    
    if (args.size() == 3) {
        g_db.variables[key].first = std::chrono::system_clock::time_point::max();
    } else {
        if (args[3] == "EX") {
            g_db.variables[key].first = Clock::now() + std::chrono::seconds(std::stoi(args[4]));
        } else if (args[3] == "PX") {
            g_db.variables[key].first = Clock::now() + std::chrono::milliseconds(std::stoi(args[4]));
        }
    }
    g_transactions.mark_dirty(key);
    return RESPBuilder::simple_string("OK");
}

std::string handle_get(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 2) return RESPBuilder::error("ERR wrong number of arguments for 'get' command");

    // Single exclusive lock: eliminates TOCTOU between expiry check and delete.
    // Previous two-lock pattern (shared → exclusive) allowed another thread to SET
    // a fresh value between the two acquisitions, which we would then wrongly delete.
    std::lock_guard lock(g_db.variables_mutex);
    auto it = g_db.variables.find(args[1]);
    if (it == g_db.variables.end()) return RESPBuilder::null_bulk_string();
    if (Clock::now() < it->second.first) return RESPBuilder::bulk_string(it->second.second);

    // Key is expired — delete and return nil atomically
    g_db.variables.erase(it);
    g_transactions.mark_dirty(args[1]);
    return RESPBuilder::null_bulk_string();
}


std::string handle_incr(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 2) return RESPBuilder::error("ERR wrong number of arguments for 'incr' command");
    std::string key = args[1];
    std::lock_guard lock(g_db.variables_mutex);
    
    if (g_db.variables.find(key) == g_db.variables.end()) {
        g_db.variables[key] = {std::chrono::system_clock::time_point::max(), "1"};
        g_transactions.mark_dirty(key);
        return RESPBuilder::integer(1);
    }
    
    try {
        int val = std::stoi(g_db.variables[key].second);
        val++;
        g_db.variables[key].second = std::to_string(val);
        g_transactions.mark_dirty(key);
        return RESPBuilder::integer(val);
    } catch (...) {
        return RESPBuilder::error("ERR value is not an integer or out of range");
    }
}

void registerString() {
    g_registry.registerHandler("set", handle_set, true);
    g_registry.registerHandler("get", handle_get);
    g_registry.registerHandler("incr", handle_incr, true);
}

}
