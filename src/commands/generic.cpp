#include "../common/config.hpp"
#include "../common/utils.hpp"
#include "../core/database.hpp"
#include "../protocol/resp_builder.hpp"
#include "handler.hpp"

namespace Commands
{

    std::string handle_ping(int client_fd, const std::vector<std::string> &args)
    {
        return RESPBuilder::simple_string("PONG");
    }

    std::string handle_echo(int client_fd, const std::vector<std::string> &args)
    {
        std::string response;
        for (size_t i = 1; i < args.size(); ++i)
        {
            response += RESPBuilder::bulk_string(args[i]);
        }
        return response;
    }

    std::string handle_info(int client_fd, const std::vector<std::string> &args)
    {
        std::string res;
        if (g_config.role == REPLICA)
        {
            res += "role:slave\n";
            res += "master_host:" + g_config.master_host + "\n";
            res += "master_port:" + std::to_string(g_config.master_port) + "\n";
        }
        else
        {
            res += "role:master\n";
            res += "master_replid:" + g_config.replid + "\n";
            res += "master_repl_offset:" + std::to_string(g_config.repl_offset) + "\n";
        }
        return RESPBuilder::bulk_string(res);
    }

    std::string handle_type(int client_fd, const std::vector<std::string> &args)
    {
        if (args.size() < 2)
            return RESPBuilder::error(
                "ERR wrong number of arguments for 'type' command");
        std::string key = args[1];
        {
            std::shared_lock lock(g_db.variables_mutex);
            if (g_db.variables.find(key) != g_db.variables.end())
                return RESPBuilder::simple_string("string");
        }
        {
            std::shared_lock lock(g_db.streams_mutex);
            if (g_db.streams.find(key) != g_db.streams.end())
                return RESPBuilder::simple_string("stream");
        }
        return RESPBuilder::simple_string("none");
    }

    std::string handle_keys(int client_fd, const std::vector<std::string> &args)
    {
        if (args.size() < 2)
            return RESPBuilder::error(
                "ERR wrong number of arguments for 'keys' command");
        std::string pattern = args[1];
        std::vector<std::string> keys;
        {
            std::shared_lock lock(g_db.variables_mutex);
            for (auto const &[key, val] : g_db.variables)
            {
                // For now, only simple '*' pattern is needed for CodeCrafters
                if (pattern == "*" || key == pattern)
                {
                    keys.push_back(RESPBuilder::bulk_string(key));
                }
            }
        }
        return RESPBuilder::array(keys);
    }

    std::string handle_config(int client_fd, const std::vector<std::string> &args)
    {
        if (args.size() < 3)
            return RESPBuilder::error(
                "ERR wrong number of arguments for 'config' command");
        std::string subcmd = to_lowercase(args[1]);
        std::string param = to_lowercase(args[2]);

        if (subcmd == "get")
        {
            if (param == "dir")
            {
                return RESPBuilder::array({RESPBuilder::bulk_string("dir"),
                                           RESPBuilder::bulk_string(g_config.dir)});
            }
            else if (param == "dbfilename")
            {
                return RESPBuilder::array(
                    {RESPBuilder::bulk_string("dbfilename"),
                     RESPBuilder::bulk_string(g_config.db_filename)});
            }
        }
        return RESPBuilder::array({});
    }

    void registerGeneric()
    {
        g_registry.registerHandler("ping", handle_ping);
        g_registry.registerHandler("echo", handle_echo);
        g_registry.registerHandler("info", handle_info);
        g_registry.registerHandler("type", handle_type);
        g_registry.registerHandler("config", handle_config);
        g_registry.registerHandler("keys", handle_keys);
    }

} // namespace Commands
