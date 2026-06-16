#pragma once
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <string>
#include <stdexcept>
#include <iostream>
#include <unistd.h>
#include <netdb.h>
#include <vector>
#include <cctype>
#include "../protocol/resp_builder.hpp"
#include "../common/utils.hpp"
#include "../commands/handler.hpp"

namespace Replication
{
    enum class ReplicaState {
        CONNECTING,
        WAIT_PONG,
        WAIT_REPLCONF_1,
        WAIT_REPLCONF_2,
        WAIT_PSYNC,
        CONNECTED
    };
    inline ReplicaState g_replica_state = ReplicaState::CONNECTING;

    void execute_replica(const std::vector<std::string> &args);

    inline std::string resp_replconf_ack(int64_t offset)
    {
        return RESPBuilder::command_array({"REPLCONF", "ACK", std::to_string(offset)});
    }

    inline void send_all(int sock, const std::string &data)
    {
        size_t sent = 0;
        while (sent < data.size())
        {
            int n = send(sock, data.data() + sent, data.size() - sent, 0);
            if (n <= 0)
                throw std::runtime_error("send failed");
            sent += (size_t)n;
        }
    }

    inline void recv_ignore(int sock)
    {
        char buf[1024];
        recv(sock, buf, sizeof(buf), 0);
    }

    inline void recv_exact(int sock, char *buf, size_t len)
    {
        size_t received = 0;
        while (received < len)
        {
            ssize_t n = recv(sock, buf + received, len - received, 0);
            if (n <= 0)
                throw std::runtime_error("recv failed");
            received += (size_t)n;
        }
    }

    inline std::string recv_line(int sock)
    {
        std::string line;
        char c;
        while (true)
        {
            if (recv(sock, &c, 1, 0) <= 0)
                throw std::runtime_error("recv failed");
            if (c == '\r')
            {
                if (recv(sock, &c, 1, 0) <= 0)
                    throw std::runtime_error("recv failed");
                if (c == '\n')
                    break;
            }
            line += c;
        }
        return line;
    }

    inline bool read_resp_command(int sock, std::vector<std::string> &args, size_t *bytes_read = nullptr)
    {
        std::string line = recv_line(sock);
        if (line.empty() || line[0] != '*')
            return false;
        size_t total_bytes = line.size() + 2;
        int n = std::stoi(line.substr(1));
        args.clear();
        for (int i = 0; i < n; i++)
        {
            std::string len_line = recv_line(sock);
            if (len_line.empty() || len_line[0] != '$')
                return false;
            total_bytes += len_line.size() + 2;
            size_t sz = (size_t)std::stoul(len_line.substr(1));
            std::string bulk(sz, '\0');
            recv_exact(sock, &bulk[0], sz);
            total_bytes += sz + 2;
            recv_line(sock); // \r\n
            args.push_back(bulk);
        }
        if (bytes_read)
            *bytes_read = total_bytes;
        return true;
    }

    inline void read_rdb(int sock)
    {
        std::string line = recv_line(sock);
        if (line.empty() || line[0] != '$')
            throw std::runtime_error("expected RDB $len");
        size_t len = (size_t)std::stoul(line.substr(1));
        std::vector<char> buf(len);
        if (len > 0)
            recv_exact(sock, buf.data(), len);
    }

    inline int connect_to_master(const std::string &host, int port)
    {
        struct addrinfo hints{}, *res;
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        int err = getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res);
        if (err != 0)
            throw std::runtime_error("getaddrinfo failed");

        int sock = -1;
        for (addrinfo *p = res; p != nullptr; p = p->ai_next)
        {
            sock = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
            if (sock < 0)
                continue;
            if (connect(sock, p->ai_addr, p->ai_addrlen) == 0)
                break;
            close(sock);
            sock = -1;
        }
        freeaddrinfo(res);
        if (sock < 0)
            throw std::runtime_error("connect failed");
        return sock;
    }

    inline size_t g_replica_offset = 0;

    inline void handle_master_read(int sock)
    {
        try {
            if (g_replica_state == ReplicaState::WAIT_PONG) {
                recv_line(sock);
                send_all(sock, RESPBuilder::command_array({"REPLCONF", "listening-port", std::to_string(g_config.port)}));
                g_replica_state = ReplicaState::WAIT_REPLCONF_1;
                return;
            } else if (g_replica_state == ReplicaState::WAIT_REPLCONF_1) {
                recv_line(sock);
                send_all(sock, RESPBuilder::command_array({"REPLCONF", "capa", "psync2"}));
                g_replica_state = ReplicaState::WAIT_REPLCONF_2;
                return;
            } else if (g_replica_state == ReplicaState::WAIT_REPLCONF_2) {
                recv_line(sock);
                send_all(sock, RESPBuilder::command_array({"PSYNC", "?", "-1"}));
                std::cout << "[replica] PSYNC sent\n";
                g_replica_state = ReplicaState::WAIT_PSYNC;
                return;
            } else if (g_replica_state == ReplicaState::WAIT_PSYNC) {
                recv_line(sock); // FULLRESYNC
                read_rdb(sock);
                g_replica_state = ReplicaState::CONNECTED;
                return;
            }

            std::vector<std::string> args;
            size_t cmd_bytes = 0;
            
            if (!read_resp_command(sock, args, &cmd_bytes)) {
                std::cout << "[replica] master connection closed\n";
                close(sock);
                return;
            }

            if (args.size() >= 3 && to_lowercase(args[0]) == "replconf" && to_lowercase(args[1]) == "getack" && args[2] == "*")
            {
                send_all(sock, resp_replconf_ack(g_replica_offset));
            }
            else
            {
                execute_replica(args);
            }
            g_replica_offset += cmd_bytes;
        } catch (const std::exception& e) {
            std::cerr << "[replica] error reading from master: " << e.what() << "\n";
            close(sock);
        }
    }

    inline int handshake(const std::string &master_host, int master_port, int local_port)
    {
        try
        {
            int sock = connect_to_master(master_host, master_port);
            std::cout << "[replica] connected to master\n";

            send_all(sock, "*1\r\n$4\r\nPING\r\n");
            g_replica_state = ReplicaState::WAIT_PONG;

            return sock; // Return socket to be added to event loop
        }
        catch (const std::exception &e)
        {
            std::cerr << "[replica] handshake failed: " << e.what() << "\n";
            return -1;
        }
    }

    inline void execute_replica(const std::vector<std::string> &args)
    {
        if (args.empty())
            return;
        std::string cmd = to_lowercase(args[0]);
        auto it = Commands::g_registry.handlers.find(cmd);
        if (it != Commands::g_registry.handlers.end())
        {
            it->second(-1, args);
        }
    }

}
