#include "handler.hpp"
#include "../protocol/resp_builder.hpp"
#include "../core/database.hpp"
#include "../common/utils.hpp"
#include <mutex>
#include <set>

namespace Commands {

std::string handle_subscribe(int client_fd, const std::vector<std::string> &args) {
    if (args.size() < 2) return RESPBuilder::error("ERR wrong number of arguments for 'subscribe' command");

    std::unique_lock lock(g_db.pubsub_mutex);
    auto &client_subs = g_db.client_subscriptions[client_fd];

    for (size_t i = 1; i < args.size(); ++i) {
        std::string channel = args[i];
        g_db.channels[channel].insert(client_fd);
        client_subs.insert(channel);

        std::string resp = "*3\r\n" + 
                           RESPBuilder::bulk_string("subscribe") +
                           RESPBuilder::bulk_string(channel) +
                           RESPBuilder::integer(client_subs.size());
        send_response(client_fd, resp);
    }

    return ""; // Response already sent
}

std::string handle_publish(int client_fd, const std::vector<std::string> &args) {
    if (args.size() != 3) return RESPBuilder::error("ERR wrong number of arguments for 'publish' command");

    std::string channel = args[1];
    std::string message = args[2];

    std::shared_lock lock(g_db.pubsub_mutex);
    int count = 0;

    auto it = g_db.channels.find(channel);
    if (it != g_db.channels.end()) {
        std::vector<std::string> msg_packet = {"message", channel, message};
        std::string serialized_msg = RESPBuilder::command_array(msg_packet);
        
        for (int target_fd : it->second) {
            send_response(target_fd, serialized_msg);
            count++;
        }
    }

    return RESPBuilder::integer(count);
}

std::string handle_unsubscribe(int client_fd, const std::vector<std::string> &args) {
    std::unique_lock lock(g_db.pubsub_mutex);
    auto &client_subs = g_db.client_subscriptions[client_fd];

    if (args.size() == 1) {
        if (client_subs.empty()) {
            return "*3\r\n" + RESPBuilder::bulk_string("unsubscribe") + RESPBuilder::null_bulk_string() + RESPBuilder::integer(0);
        }
        // Unsubscribe from all
        std::set<std::string> subs_to_remove = client_subs;
        for (const auto& channel : subs_to_remove) {
            g_db.channels[channel].erase(client_fd);
            client_subs.erase(channel);
            
            std::string resp = "*3\r\n" + 
                               RESPBuilder::bulk_string("unsubscribe") +
                               RESPBuilder::bulk_string(channel) +
                               RESPBuilder::integer(client_subs.size());
            send_response(client_fd, resp);
        }
    } else {
        for (size_t i = 1; i < args.size(); ++i) {
            std::string channel = args[i];
            g_db.channels[channel].erase(client_fd);
            client_subs.erase(channel);

            std::string resp = "*3\r\n" + 
                               RESPBuilder::bulk_string("unsubscribe") +
                               RESPBuilder::bulk_string(channel) +
                               RESPBuilder::integer(client_subs.size());
            send_response(client_fd, resp);
        }
    }

    return ""; // Response already sent
}

void registerPubSub() {
    g_registry.registerHandler("subscribe", handle_subscribe);
    g_registry.registerHandler("publish", handle_publish);
    g_registry.registerHandler("unsubscribe", handle_unsubscribe);
}

}
