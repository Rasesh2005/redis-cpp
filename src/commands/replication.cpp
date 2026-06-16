#include "handler.hpp"
#include "../protocol/resp_builder.hpp"
#include "../common/config.hpp"
#include "../common/utils.hpp"
#include "../replication/replication_state.hpp"

namespace Commands {

std::string handle_replconf(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 3) return RESPBuilder::error("ERR syntax error");
    return RESPBuilder::simple_string("OK");
}

std::string handle_psync(int client_fd, const std::vector<std::string> &args) {
    std::string fullresync = "FULLRESYNC " + g_config.replid + " 0";
    send_response(client_fd, RESPBuilder::simple_string(fullresync));

    // Send RDB file
    static const unsigned char EMPTY_RDB[] = {
        0x52, 0x45, 0x44, 0x49, 0x53, 0x30, 0x30, 0x30,
        0x36, 0xfe, 0x00, 0xff, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00};
    std::string rdb_msg = "$" + std::to_string(sizeof(EMPTY_RDB)) + "\r\n";
    send_response(client_fd, rdb_msg);
    send(client_fd, EMPTY_RDB, sizeof(EMPTY_RDB), 0);

    {
        std::lock_guard lock(g_replication.replicas_mutex);
        g_replication.replica_fds.push_back(client_fd);
    }
    {
        std::lock_guard lock(g_replication.replica_offsets_mutex);
        g_replication.replica_offsets[client_fd] = 0;
    }
    return "";
}

std::string handle_wait(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 3) return RESPBuilder::error("ERR syntax error");
    int numreplicas = std::stoi(args[1]);
    int timeout_ms = std::stoi(args[2]);

    {
        std::lock_guard lock(g_replication.replicas_mutex);
        if (g_replication.replica_fds.empty()) return RESPBuilder::integer(0);
        if (g_config.repl_offset == 0) return RESPBuilder::integer(g_replication.replica_fds.size());
    }

    std::string getack = RESPBuilder::command_array({"REPLCONF", "GETACK", "*"});
    {
        std::lock_guard lock(g_replication.replicas_mutex);
        for (int fd : g_replication.replica_fds) send_response(fd, getack);
    }

    auto deadline = std::chrono::system_clock::now() + std::chrono::milliseconds(timeout_ms);
    int acked = 0;
    {
        std::unique_lock lock(g_replication.replica_offsets_mutex);
        g_replication.replica_offsets_cv.wait_until(lock, deadline, [&] {
            std::lock_guard lock2(g_replication.replicas_mutex);
            acked = 0;
            for (int fd : g_replication.replica_fds) {
                if (g_replication.replica_offsets.count(fd) && g_replication.replica_offsets[fd] >= g_config.repl_offset)
                    acked++;
            }
            return acked >= numreplicas;
        });
    }
    return RESPBuilder::integer(acked);
}

void registerReplication() {
    g_registry.registerHandler("replconf", handle_replconf);
    g_registry.registerHandler("psync", handle_psync);
    g_registry.registerHandler("wait", handle_wait);
}

}
