#include "handler.hpp"
#include "../protocol/resp_builder.hpp"
#include "../core/database.hpp"
#include "../core/transaction.hpp"
#include <mutex>
#include <string>
#include <iomanip>
#include <sstream>

namespace Commands {

std::string handle_zadd(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 4 || args.size() % 2 != 0) {
        return RESPBuilder::error("ERR wrong number of arguments for 'zadd' command");
    }

    std::string key = args[1];
    std::unique_lock lock(g_db.zsets_mutex);
    auto &zs = g_db.zsets[key];

    int added = 0;
    for (size_t i = 2; i < args.size(); i += 2) {
        double score;
        try {
            score = std::stod(args[i]);
        } catch (...) {
            return RESPBuilder::error("ERR value is not a valid float");
        }
        std::string member = args[i + 1];

        if (zs.dict.count(member)) {
            double old_score = zs.dict[member];
            if (old_score != score) {
                zslDelete(zs.zsl, old_score, member);
                zslInsert(zs.zsl, score, member);
                zs.dict[member] = score;
            }
        } else {
            zslInsert(zs.zsl, score, member);
            zs.dict[member] = score;
            added++;
        }
    }

    if (added > 0 || args.size() > 4) { // Only mark dirty if something might have changed
        g_transactions.mark_dirty(key);
    }
    // Alternatively, just mark dirty always
    g_transactions.mark_dirty(key);

    return RESPBuilder::integer(added);
}

std::string handle_zcard(int client_fd, const std::vector<std::string> &args) {
    if (args.size() != 2) return RESPBuilder::error("ERR wrong number of arguments for 'zcard' command");

    std::string key = args[1];
    std::shared_lock lock(g_db.zsets_mutex);
    if (!g_db.zsets.count(key)) return RESPBuilder::integer(0);

    return RESPBuilder::integer(g_db.zsets[key].zsl->length);
}

std::string handle_zscore(int client_fd, const std::vector<std::string> &args) {
    if (args.size() != 3) return RESPBuilder::error("ERR wrong number of arguments for 'zscore' command");

    std::string key = args[1];
    std::string member = args[2];
    std::shared_lock lock(g_db.zsets_mutex);
    if (!g_db.zsets.count(key)) return RESPBuilder::null_bulk_string();

    auto &zs = g_db.zsets[key];
    if (zs.dict.count(member)) {
        std::ostringstream oss;
        oss << std::setprecision(17) << zs.dict[member];
        return RESPBuilder::bulk_string(oss.str());
    }
    return RESPBuilder::null_bulk_string();
}

std::string handle_zrank(int client_fd, const std::vector<std::string> &args) {
    if (args.size() != 3) return RESPBuilder::error("ERR wrong number of arguments for 'zrank' command");

    std::string key = args[1];
    std::string member = args[2];
    std::shared_lock lock(g_db.zsets_mutex);
    if (!g_db.zsets.count(key)) return RESPBuilder::null_bulk_string();

    auto &zs = g_db.zsets[key];
    if (!zs.dict.count(member)) return RESPBuilder::null_bulk_string();

    unsigned long rank = zslGetRank(zs.zsl, zs.dict[member], member);
    if (rank == 0) return RESPBuilder::null_bulk_string();

    return RESPBuilder::integer(rank - 1); // 0-based rank
}

std::string handle_zrange(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 4) return RESPBuilder::error("ERR wrong number of arguments for 'zrange' command");

    std::string key = args[1];
    int start, stop;
    try {
        start = std::stoi(args[2]);
        stop = std::stoi(args[3]);
    } catch (...) {
        return RESPBuilder::error("ERR value is not an integer or out of range");
    }

    std::shared_lock lock(g_db.zsets_mutex);
    if (!g_db.zsets.count(key)) return "*0\r\n";

    auto &zs = g_db.zsets[key];
    long length = (long)zs.zsl->length;

    // Handle negative indexes
    if (start < 0) start = length + start;
    if (stop < 0) stop = length + stop;

    if (start < 0) start = 0;
    if (stop < 0) stop = -1; // stop < start means empty result
    if (start >= length) return "*0\r\n";
    if (stop >= length) stop = length - 1;

    if (start > stop) return "*0\r\n";

    std::vector<std::string> result;
    SkipListNode* x = zslGetElementByRank(zs.zsl, start + 1);
    long range_len = stop - start + 1;

    while (x && range_len--) {
        result.push_back(RESPBuilder::bulk_string(x->member));
        x = x->level[0].forward;
    }

    return RESPBuilder::array(result);
}

std::string handle_zrem(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 3) return RESPBuilder::error("ERR wrong number of arguments for 'zrem' command");

    std::string key = args[1];
    std::unique_lock lock(g_db.zsets_mutex);
    if (!g_db.zsets.count(key)) return RESPBuilder::integer(0);

    auto &zs = g_db.zsets[key];
    int removed = 0;
    for (size_t i = 2; i < args.size(); ++i) {
        std::string member = args[i];
        if (zs.dict.count(member)) {
            double score = zs.dict[member];
            if (zslDelete(zs.zsl, score, member)) {
                zs.dict.erase(member);
                removed++;
            }
        }
    }
    
    if (removed > 0) g_transactions.mark_dirty(key);
    
    return RESPBuilder::integer(removed);
}

void registerZSet() {
    g_registry.registerHandler("zadd", handle_zadd);
    g_registry.registerHandler("zcard", handle_zcard);
    g_registry.registerHandler("zscore", handle_zscore);
    g_registry.registerHandler("zrank", handle_zrank);
    g_registry.registerHandler("zrange", handle_zrange);
    g_registry.registerHandler("zrem", handle_zrem);
}

}
