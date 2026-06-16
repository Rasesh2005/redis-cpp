#include "handler.hpp"
#include "../protocol/resp_builder.hpp"
#include "../core/transaction.hpp"
#include "../common/utils.hpp"

namespace Commands {

std::string handle_multi(int client_fd, const std::vector<std::string> &args) {
    std::lock_guard lock(g_transactions.txns_mutex);
    auto &txn = g_transactions.client_txns[client_fd];
    if (txn.multi_on) return RESPBuilder::error("ERR MULTI calls can not be nested");
    txn.multi_on = true;
    txn.client_fd = client_fd;
    txn.queued_cmd.clear();
    return RESPBuilder::simple_string("OK");
}

std::string handle_watch(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 2) return RESPBuilder::error("ERR wrong number of arguments for 'watch' command");
    
    std::lock_guard lock(g_transactions.txns_mutex);
    auto &txn = g_transactions.client_txns[client_fd];
    if (txn.multi_on) return RESPBuilder::error("ERR WATCH inside MULTI is not allowed");
    
    for (size_t i = 1; i < args.size(); ++i) {
        txn.watched_keys.insert(args[i]);
    }
    return RESPBuilder::simple_string("OK");
}

std::string handle_unwatch(int client_fd, const std::vector<std::string> &args) {
    if (args.size() != 1) return RESPBuilder::error("ERR wrong number of arguments for 'unwatch' command");
    
    std::lock_guard lock(g_transactions.txns_mutex);
    auto &txn = g_transactions.client_txns[client_fd];
    txn.watched_keys.clear();
    txn.dirty = false;
    return RESPBuilder::simple_string("OK");
}

std::string handle_exec(int client_fd, const std::vector<std::string> &args) {
    std::vector<std::vector<std::string>> queued;
    bool was_dirty = false;
    {
        std::lock_guard lock(g_transactions.txns_mutex);
        auto &txn = g_transactions.client_txns[client_fd];
        if (!txn.multi_on) return RESPBuilder::error("ERR EXEC without MULTI");
        queued = txn.queued_cmd;
        was_dirty = txn.dirty;

        // UNWATCH on EXEC
        txn.multi_on = false;
        txn.queued_cmd.clear();
        txn.watched_keys.clear();
        txn.dirty = false;
    }

    if (was_dirty) {
        return RESPBuilder::null_array();
    }

    std::vector<std::string> results;
    for (auto &cmd : queued) {
        std::string name = to_lowercase(cmd[0]);
        auto it = g_registry.handlers.find(name);
        if (it != g_registry.handlers.end()) {
            results.push_back(it->second(client_fd, cmd));
        } else {
            results.push_back(RESPBuilder::error("ERR unknown command '" + name + "'"));
        }
    }
    return RESPBuilder::array(results);
}

std::string handle_discard(int client_fd, const std::vector<std::string> &args) {
    std::lock_guard lock(g_transactions.txns_mutex);
    auto &txn = g_transactions.client_txns[client_fd];
    if (!txn.multi_on) return RESPBuilder::error("ERR DISCARD without MULTI");
    
    // UNWATCH on DISCARD
    txn.multi_on = false;
    txn.queued_cmd.clear();
    txn.watched_keys.clear();
    txn.dirty = false;
    
    return RESPBuilder::simple_string("OK");
}

void registerTransaction() {
    g_registry.registerHandler("multi", handle_multi);
    g_registry.registerHandler("exec", handle_exec);
    g_registry.registerHandler("discard", handle_discard);
    g_registry.registerHandler("watch", handle_watch);
    g_registry.registerHandler("unwatch", handle_unwatch);
}

}
