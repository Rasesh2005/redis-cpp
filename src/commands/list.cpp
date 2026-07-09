#include "handler.hpp"
#include "../protocol/resp_builder.hpp"
#include "../core/database.hpp"
#include "../common/utils.hpp"
#include "../core/transaction.hpp"
#include <algorithm>

namespace Commands {

std::string handle_rpush(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 3) return RESPBuilder::error("ERR wrong number of arguments for 'rpush' command");
    std::string key = args[1];
    std::lock_guard lk_lists(g_db.lists_mutex);
    std::lock_guard lk_blocks(g_db.blocks_mutex);
    std::deque<std::string> &q = g_db.lists[key];
    for (size_t i = 2; i < args.size(); i++) {
        q.push_back(args[i]);
    }
    
    g_transactions.mark_dirty(key);

    int list_length = q.size();
    while (g_db.blocks[key].size() && q.size()) {
        if (Clock::now() >= g_db.blocks[key].front().first) {
            g_db.blocks[key].pop();
            continue;
        }
        std::string response = "*2\r\n$" + std::to_string(key.size()) + "\r\n" + key + "\r\n";
        response += "$" + std::to_string(q.front().size()) + "\r\n" + q.front() + "\r\n";
        send_response(g_db.blocks[key].front().second, response);
        g_db.blocked_clients.erase({g_db.blocks[key].front()});
        g_db.blocks[key].pop();
        q.pop_front();
    }
    g_db.blocks_cv.notify_all();
    return RESPBuilder::integer(list_length);
}

std::string handle_lpush(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 3) return RESPBuilder::error("ERR wrong number of arguments for 'lpush' command");
    std::string key = args[1];
    std::lock_guard lk_lists(g_db.lists_mutex);
    std::lock_guard lk_blocks(g_db.blocks_mutex);
    std::deque<std::string> &q = g_db.lists[key];
    for (size_t i = 2; i < args.size(); i++) {
        q.push_front(args[i]);
    }
    
    g_transactions.mark_dirty(key);

    int list_length = q.size();
    while (g_db.blocks[key].size() && q.size()) {
        if (Clock::now() >= g_db.blocks[key].front().first) {
            g_db.blocks[key].pop();
            continue;
        }
        std::string response = "*2\r\n$" + std::to_string(key.size()) + "\r\n" + key + "\r\n";
        response += "$" + std::to_string(q.front().size()) + "\r\n" + q.front() + "\r\n";
        send_response(g_db.blocks[key].front().second, response);
        g_db.blocked_clients.erase({g_db.blocks[key].front()});
        g_db.blocks[key].pop();
        q.pop_front();
    }
    g_db.blocks_cv.notify_all();
    return RESPBuilder::integer(list_length);
}

std::string handle_lrange(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 4) return RESPBuilder::error("ERR wrong number of arguments for 'lrange' command");
    std::string key = args[1];
    std::shared_lock lock(g_db.lists_mutex);
    std::deque<std::string> &q = g_db.lists[key];
    int len = q.size();
    int start = std::stoi(args[2]);
    int end = std::stoi(args[3]);

    if (start < 0) start = std::max(0, len + start);
    if (end < 0) end = len + end;
    if (end >= (int)q.size()) end = (int)q.size() - 1;

    std::vector<std::string> ans;
    for (int i = start; i <= end; i++) ans.push_back(q.at(i));

    std::string response = "*" + std::to_string(ans.size()) + "\r\n";
    for (const auto& item : ans) response += RESPBuilder::bulk_string(item);
    return response;
}

std::string handle_llen(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 2) return RESPBuilder::error("ERR wrong number of arguments for 'llen' command");
    std::string key = args[1];
    std::shared_lock lock(g_db.lists_mutex);
    return RESPBuilder::integer(g_db.lists[key].size());
}

std::string handle_lpop(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 2) return RESPBuilder::error("ERR wrong number of arguments for 'lpop' command");
    std::string key = args[1];
    std::lock_guard lock(g_db.lists_mutex);
    std::deque<std::string> &q = g_db.lists[key];

    if (q.empty()) return RESPBuilder::null_bulk_string();

    g_transactions.mark_dirty(key);

    if (args.size() == 2) {
        std::string result = RESPBuilder::bulk_string(q.front());
        q.pop_front();
        return result;
    } else {
        int count = std::stoi(args[2]);
        if (count > (int)q.size()) count = q.size();
        std::vector<std::string> ans;
        for (int i = 0; i < count; i++) {
            ans.push_back(q.front());
            q.pop_front();
        }
        std::string response = "*" + std::to_string(ans.size()) + "\r\n";
        for (const auto& item : ans) response += RESPBuilder::bulk_string(item);
        return response;
    }
}

std::string handle_rpop(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 2) return RESPBuilder::error("ERR wrong number of arguments for 'rpop' command");
    std::string key = args[1];
    std::lock_guard lock(g_db.lists_mutex);
    std::deque<std::string> &q = g_db.lists[key];

    if (q.empty()) return RESPBuilder::null_bulk_string();

    g_transactions.mark_dirty(key);

    if (args.size() == 2) {
        std::string result = RESPBuilder::bulk_string(q.back());
        q.pop_back();
        return result;
    } else {
        int count = std::stoi(args[2]);
        if (count > (int)q.size()) count = q.size();
        std::vector<std::string> ans;
        for (int i = 0; i < count; i++) {
            ans.push_back(q.back());
            q.pop_back();
        }
        std::string response = "*" + std::to_string(ans.size()) + "\r\n";
        for (const auto& item : ans) response += RESPBuilder::bulk_string(item);
        return response;
    }
}

std::string handle_blpop(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 3) return RESPBuilder::error("ERR wrong number of arguments for 'blpop' command");
    std::string key = args[1];
    Clock::time_point exp;

    {
        std::unique_lock<std::mutex> lock(g_db.blocks_mutex);
        if (std::stof(args[2]) != 0) {
            exp = Clock::now() + std::chrono::milliseconds(int(std::stof(args[2]) * 1000));
        } else {
            exp = std::chrono::system_clock::time_point::max();
        }
        g_db.blocks[key].push({exp, client_fd});
        g_db.blocked_clients.insert({exp, client_fd});

        g_db.blocks_cv.wait_until(lock, exp, [&] { return !g_db.blocked_clients.contains({exp, client_fd}); });

        if (g_db.blocked_clients.contains({exp, client_fd})) {
            g_db.blocked_clients.erase({exp, client_fd});
            return "*-1\r\n";
        }
    }
    return ""; // Response already sent
}

void registerList() {
    g_registry.registerHandler("rpush", handle_rpush, true);
    g_registry.registerHandler("lpush", handle_lpush, true);
    g_registry.registerHandler("lrange", handle_lrange);
    g_registry.registerHandler("llen", handle_llen);
    g_registry.registerHandler("lpop", handle_lpop, true);
    g_registry.registerHandler("rpop", handle_rpop, true);
    g_registry.registerHandler("blpop", handle_blpop);
}

}
