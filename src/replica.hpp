#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <string>
#include <stdexcept>
#include <iostream>
#include <unistd.h>
#include <netdb.h>
#include <vector>
#include <sstream>
#include <cctype>
#include "resp_builder.hpp"

void execute_replica(const std::vector<std::string> &args);

std::string resp_replconf_ack(int64_t offset)
{
    return RESPBuilder::command_array({"REPLCONF", "ACK", std::to_string(offset)});
}

void send_all(int sock, const std::string &data)
{
    int sent = 0;
    while (sent < data.size())
    {
        int n = send(sock, data.data() + sent, data.size() - sent, 0);
        if (n <= 0)
        {
            throw std::runtime_error("send failed");
        }
        sent += n;
    }
}

void recv_ignore(int sock)
{
    char buf[1024];
    recv(sock, buf, sizeof(buf), 0);
}

void recv_exact(int sock, char *buf, size_t len)
{
    size_t received = 0;
    while (received < len)
    {
        ssize_t n = recv(sock, buf + received, len - received, 0);
        if (n <= 0)
            throw std::runtime_error("recv failed");
        received += n;
    }
}

std::string recv_line(int sock)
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

bool read_resp_command(int sock, std::vector<std::string> &args, size_t *bytes_read = nullptr)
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
        size_t sz = std::stoul(len_line.substr(1));
        std::string bulk(sz, '\0');
        recv_exact(sock, &bulk[0], sz);
        total_bytes += sz + 2;
        recv_line(sock);
        args.push_back(bulk);
    }
    if (bytes_read)
        *bytes_read = total_bytes;
    return true;
}

void read_rdb(int sock)
{
    std::string line = recv_line(sock);
    if (line.empty() || line[0] != '$')
        throw std::runtime_error("expected RDB $len");
    size_t len = std::stoul(line.substr(1));
    std::vector<char> buf(len);
    recv_exact(sock, buf.data(), len);
}

std::string resp_ping()
{
    return "*1\r\n$4\r\nPING\r\n";
}

std::string resp_replconf_port(int port)
{
    std::string p = std::to_string(port);
    return "*3\r\n"
           "$8\r\nREPLCONF\r\n"
           "$14\r\nlistening-port\r\n"
           "$" +
           std::to_string(p.size()) + "\r\n" +
           p + "\r\n";
}

std::string resp_replconf_capa()
{
    return "*3\r\n"
           "$8\r\nREPLCONF\r\n"
           "$4\r\ncapa\r\n"
           "$6\r\npsync2\r\n";
}

std::string resp_psync()
{
    return "*3\r\n"
           "$5\r\nPSYNC\r\n"
           "$1\r\n?\r\n"
           "$2\r\n-1\r\n";
}
int connect_to_master(const std::string &host, int port)
{
    struct addrinfo hints{}, *res;

    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    int err = getaddrinfo(host.c_str(),
                          std::to_string(port).c_str(),
                          &hints,
                          &res);
    if (err != 0)
    {
        throw std::runtime_error("getaddrinfo failed");
    }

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

void replica_handshake(
    const std::string &master_host,
    int master_port,
    int local_port)
{
    try
    {
        int sock = connect_to_master(master_host, master_port);
        std::cout << "[replica] connected to master\n";

        send_all(sock, resp_ping());
        recv_ignore(sock);

        send_all(sock, resp_replconf_port(local_port));
        recv_ignore(sock);

        send_all(sock, resp_replconf_capa());
        recv_ignore(sock);

        send_all(sock, resp_psync());

        std::cout << "[replica] PSYNC sent\n";

        recv_line(sock);
        read_rdb(sock);

        std::vector<std::string> args;
        size_t replica_offset = 0;
        while (true)
        {
            size_t cmd_bytes = 0;
            if (!read_resp_command(sock, args, &cmd_bytes))
                break;

            std::string cmd0 = args.size() > 0 ? args[0] : "";
            std::string cmd1 = args.size() > 1 ? args[1] : "";
            for (auto &c : cmd0)
                c = (char)std::tolower((unsigned char)c);
            for (auto &c : cmd1)
                c = (char)std::tolower((unsigned char)c);
            if (args.size() >= 3 && cmd0 == "replconf" && cmd1 == "getack" && args[2] == "*")
            {
                send_all(sock, resp_replconf_ack(replica_offset));
            }
            else
            {
                execute_replica(args);
            }
            replica_offset += cmd_bytes;
        }
    }
    catch (const std::exception &e)
    {
        std::cerr << "[replica] handshake failed: " << e.what() << "\n";
    }
}
