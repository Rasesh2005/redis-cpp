#pragma once
#include <string>
#include <vector>
#include <functional>
#include <unordered_map>
#include <set>

namespace Commands {

using CommandHandler = std::function<std::string(int, const std::vector<std::string> &)>;

class CommandRegistry {
public:
    std::unordered_map<std::string, CommandHandler> handlers;
    std::set<std::string> write_commands;

    static CommandRegistry& getInstance() {
        static CommandRegistry instance;
        return instance;
    }

    void registerHandler(const std::string& name, CommandHandler handler, bool isWrite = false) {
        handlers[name] = handler;
        if (isWrite) {
            write_commands.insert(name);
        }
    }

private:
    CommandRegistry() = default;
};

inline CommandRegistry& g_registry = CommandRegistry::getInstance();

void initAll();

}
