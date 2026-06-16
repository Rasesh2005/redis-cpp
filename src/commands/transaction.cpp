#include "handler.hpp"
#include "../protocol/resp_builder.hpp"
#include "../core/transaction.hpp"
#include "../common/utils.hpp"

namespace Commands {

std::string handle_multi(int client_fd, const std::vector<std::string> &args) {
    std::lock_guard lock(g_transactions.txns_mutex);
    auto &txn = g_transactions.client_txns[client_fd];
    txn.multi_on = true;
    txn.client_fd = client_fd;
    txn.queued_cmd.clear();
    return RESPBuilder::simple_string("OK");
}

std::string handle_exec(int client_fd, const std::vector<std::string> &args) {
    std::vector<std::vector<std::string>> queued;
    {
        std::lock_guard lock(g_transactions.txns_mutex);
        auto &txn = g_transactions.client_txns[client_fd];
        if (!txn.multi_on) return RESPBuilder::error("ERR EXEC without MULTI");
        queued = txn.queued_cmd;
        txn.multi_on = false;
        txn.queued_cmd.clear();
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
    txn.multi_on = false;
    txn.queued_cmd.clear();
    return RESPBuilder::simple_string("OK");
}

void registerTransaction() {
    g_registry.registerHandler("multi", handle_multi);
    g_registry.registerHandler("exec", handle_exec);
    g_registry.registerHandler("discard", handle_discard);
}

}
