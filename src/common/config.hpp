#pragma once
#include <string>

enum Role {
    MASTER,
    REPLICA
};

struct Config {
    Role role = MASTER;
    std::string master_host;
    int master_port = 0;
    int port = 6379;
    std::string replid = "8371b4fb1155b71f4a04d3e1bc3e18c4a990aeeb";
    int64_t repl_offset = 0;

    // Storage configuration
    std::string dir;
    std::string db_filename;

    // Authentication
    std::string requirepass;
};

inline Config g_config;
