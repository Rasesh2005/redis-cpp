#include "../common/config.hpp"
#include "../common/utils.hpp"
#include "../protocol/resp_builder.hpp"
#include "../network/connection.hpp"
#include "handler.hpp"
#include <vector>
#include <string>

namespace Commands {

std::string handle_auth(int client_fd, const std::vector<std::string>& args) {
    if (args.size() < 2) {
        return RESPBuilder::error("ERR wrong number of arguments for 'auth' command");
    }

    std::string password;
    if (args.size() == 2) {
        password = args[1];
    } else {
        // AUTH <username> <password>
        password = args[2];
    }

    if (g_config.requirepass.empty() || password == g_config.requirepass) {
        std::unique_lock lock(Network::g_auth_mutex);
        Network::g_authenticated[client_fd] = true;
        return RESPBuilder::simple_string("OK");
    } else {
        return RESPBuilder::error("WRONGPASS invalid password");
    }
}

std::string handle_acl(int client_fd, const std::vector<std::string>& args) {
    if (args.size() < 2) {
        return RESPBuilder::error("ERR wrong number of arguments for 'acl' command");
    }

    std::string subcmd = to_lowercase(args[1]);
    if (subcmd == "whoami") {
        return RESPBuilder::bulk_string("default");
    } else if (subcmd == "getuser" && args.size() >= 3) {
        std::string username = args[2];
        if (username == "default") {
            std::vector<std::string> flags = {"on", "allkeys", "allchannels", "allcommands"};
            std::vector<std::string> passwords;
            if (g_config.requirepass.empty()) {
                flags.push_back("nopass");
            } else {
                passwords.push_back(crypto::sha256(g_config.requirepass));
            }

            std::vector<std::string> res;
            res.push_back(RESPBuilder::bulk_string("flags"));
            
            std::vector<std::string> flag_resp;
            for(const auto& f : flags) flag_resp.push_back(RESPBuilder::bulk_string(f));
            res.push_back(RESPBuilder::array(flag_resp));

            res.push_back(RESPBuilder::bulk_string("passwords"));
            std::vector<std::string> pass_resp;
            for(const auto& p : passwords) pass_resp.push_back(RESPBuilder::bulk_string(p));
            res.push_back(RESPBuilder::array(pass_resp));
            
            res.push_back(RESPBuilder::bulk_string("commands"));
            res.push_back(RESPBuilder::bulk_string("+@all"));

            res.push_back(RESPBuilder::bulk_string("keys"));
            std::vector<std::string> keys_resp = {RESPBuilder::bulk_string("~*")};
            res.push_back(RESPBuilder::array(keys_resp));

            res.push_back(RESPBuilder::bulk_string("channels"));
            std::vector<std::string> chan_resp = {RESPBuilder::bulk_string("&*")};
            res.push_back(RESPBuilder::array(chan_resp));

            return RESPBuilder::array(res);
        }
        return RESPBuilder::error("ERR user not found");
    } else if (subcmd == "setuser" && args.size() >= 3) {
        std::string username = args[2];
        if (username == "default") {
            for (size_t i = 3; i < args.size(); ++i) {
                std::string rule = args[i];
                if (rule.starts_with(">")) {
                    g_config.requirepass = rule.substr(1);
                    std::unique_lock lock(Network::g_auth_mutex);
                    Network::g_authenticated[client_fd] = true;
                } else if (rule == "nopass") {
                    g_config.requirepass = "";
                }
            }
            return RESPBuilder::simple_string("OK");
        }
    }

    return RESPBuilder::error("ERR unknown ACL subcommand '" + subcmd + "'");
}

void registerAuth() {
    g_registry.registerHandler("auth", handle_auth);
    g_registry.registerHandler("acl", handle_acl);
}

} // namespace Commands
