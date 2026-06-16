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

namespace Network
{

    inline void execute(int client_fd, std::vector<std::string> &args)
    {
        if (args.empty())
            return;
        std::string cmd = to_lowercase(args[0]);

        // Transaction handling
        {
            std::lock_guard lock(g_transactions.txns_mutex);
            auto &txn = g_transactions.client_txns[client_fd];
            if (txn.multi_on && cmd != "exec" && cmd != "discard")
            {
                txn.queued_cmd.push_back(args);
                send_response(client_fd, RESPBuilder::simple_string("QUEUED"));
                return;
            }
        }

        auto it = Commands::g_registry.handlers.find(cmd);
        if (it != Commands::g_registry.handlers.end())
        {
            std::string response = it->second(client_fd, args);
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

        Replication::remove_replica(client_fd);
        std::cout << "Exiting Client: " << client_fd << std::endl;
        close(client_fd);
    }

}
