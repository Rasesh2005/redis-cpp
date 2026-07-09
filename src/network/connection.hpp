#pragma once
#include <string>
#include <vector>
#include <iostream>
#include <unistd.h>
#include <sys/socket.h>
#include "../common/utils.hpp"
#include "../protocol/resp_parser.hpp"
#include "../protocol/resp_builder.hpp"
#include "../commands/handler.hpp"
#include "../core/transaction.hpp"
#include "../replication/master.hpp"
#include <mutex>
#include <shared_mutex>
#include "../core/database.hpp"

namespace Network
{
    inline std::unordered_map<int, bool> g_authenticated;
    inline std::shared_mutex g_auth_mutex;
    inline std::shared_mutex global_exec_mutex;

    inline void execute(int client_fd, std::vector<std::string> &args)
    {
        if (args.empty())
            return;
        std::string cmd = to_lowercase(args[0]);

        // Authentication enforcement
        if (!g_config.requirepass.empty()) {
            bool auth = false;
            {
                std::shared_lock lock(g_auth_mutex);
                auto it = g_authenticated.find(client_fd);
                if (it != g_authenticated.end()) auth = it->second;
            }
            if (!auth && cmd != "auth") {
                send_response(client_fd, RESPBuilder::error("NOAUTH Authentication required."));
                return;
            }
        }

        // Transaction handling
        {
            std::lock_guard lock(g_transactions.txns_mutex);
            auto &txn = g_transactions.client_txns[client_fd];
            if (txn.multi_on && cmd != "exec" && cmd != "discard" && cmd != "watch" && cmd != "unwatch" && cmd != "multi")
            {
                txn.queued_cmd.push_back(args);
                send_response(client_fd, RESPBuilder::simple_string("QUEUED"));
                return;
            }
        }

        // Pub/Sub context check
        {
            std::shared_lock lock(g_db.pubsub_mutex);
            auto it = g_db.client_subscriptions.find(client_fd);
            if (it != g_db.client_subscriptions.end() && !it->second.empty()) {
                // Client is in subscribed mode
                if (cmd != "subscribe" && cmd != "unsubscribe" && cmd != "psubscribe" && cmd != "punsubscribe" && cmd != "ping") {
                    send_response(client_fd, RESPBuilder::error("ERR Can't execute '" + cmd + "': only (P)SUBSCRIBE / (P)UNSUBSCRIBE / PING are allowed in this context"));
                    return;
                }
                if (cmd == "ping") {
                    std::vector<std::string> ping_resp = {"pong", args.size() > 1 ? args[1] : ""};
                    send_response(client_fd, RESPBuilder::command_array(ping_resp));
                    return;
                }
            }
        }

        auto it = Commands::g_registry.handlers.find(cmd);
        if (it != Commands::g_registry.handlers.end())
        {
            if (g_config.role == REPLICA && Commands::g_registry.write_commands.count(cmd))
            {
                send_response(client_fd, RESPBuilder::error("READONLY You can't write against a read only replica."));
                return;
            }

            std::string response;
            if (cmd == "exec") {
                std::unique_lock<std::shared_mutex> exec_lock(global_exec_mutex);
                response = it->second(client_fd, args);
            } else {
                std::shared_lock<std::shared_mutex> exec_lock(global_exec_mutex);
                response = it->second(client_fd, args);
            }

            if (!response.empty())
                send_response(client_fd, response);
            if (Commands::g_registry.write_commands.count(cmd))
            {
                Replication::propagate_to_replicas(args);
            }
        }
        else
        {
            send_response(client_fd, RESPBuilder::error("ERR unknown command '" + cmd + "'"));
        }
    }

    inline void handle_client(int client_fd)
    {
        std::cout << "Client " << client_fd << " connected\n";

        if (g_config.requirepass.empty()) {
            std::unique_lock lock(g_auth_mutex);
            g_authenticated[client_fd] = true;
        }

        char temp[1024];

        while (true)
        {
            ssize_t bytes = recv(client_fd, temp, sizeof(temp) - 1, 0);
            if (bytes <= 0)
                break;
            temp[bytes] = '\0';

            std::vector<std::string> args;
            RESPParser::parse_args(temp, args);

            if (Replication::try_handle_replica_ack(client_fd, args))
                continue;
            execute(client_fd, args);
        }

        // Pub/Sub Cleanup
        {
            std::unique_lock lock(g_db.pubsub_mutex);
            if (g_db.client_subscriptions.count(client_fd)) {
                for (const auto& channel : g_db.client_subscriptions[client_fd]) {
                    g_db.channels[channel].erase(client_fd);
                }
                g_db.client_subscriptions.erase(client_fd);
            }
        }
        {
            std::unique_lock lock(g_auth_mutex);
            g_authenticated.erase(client_fd);
        }

        Replication::remove_replica(client_fd);
        std::cout << "Exiting Client: " << client_fd << std::endl;
        close(client_fd);
    }

}
