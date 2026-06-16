#include <arpa/inet.h>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <netdb.h>
#include <string>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <sys/epoll.h>

#include "common/config.hpp"
#include "commands/handler.hpp"
#include "replication/replica.hpp"
#include "network/connection.hpp"
#include "core/rdb.hpp"
#include "network/event_loop.hpp"

int main(int argc, char **argv)
{
	std::cout << std::unitbuf;
	std::cerr << std::unitbuf;

	for (int i = 1; i < argc; i++)
	{
		std::string arg = argv[i];
		if (arg == "--port" && i + 1 < argc)
		{
			g_config.port = std::stoi(argv[++i]);
		}
		else if (arg == "--replicaof" && i + 1 < argc)
		{
			g_config.role = REPLICA;
			std::istringstream iss(argv[++i]);
			iss >> g_config.master_host >> g_config.master_port;
		}
		else if (arg == "--dir" && i + 1 < argc)
		{
			g_config.dir = argv[++i];
		}
		else if (arg == "--dbfilename" && i + 1 < argc)
		{
			g_config.db_filename = argv[++i];
		}
		else if (arg == "--requirepass" && i + 1 < argc)
		{
			g_config.requirepass = argv[++i];
		}
	}

	Storage::load_rdb(g_config.dir, g_config.db_filename);

	int server_fd = socket(AF_INET, SOCK_STREAM, 0);
	int reuse = 1;
	setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

	struct sockaddr_in server_addr;
	server_addr.sin_family = AF_INET;
	server_addr.sin_addr.s_addr = INADDR_ANY;
	server_addr.sin_port = htons(g_config.port);

	if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) != 0)
	{
		std::cerr << "Failed to bind to port " << g_config.port << "\n";
		return 1;
	}

	listen(server_fd, 5);
	std::cout << "Redis server listening on port " << g_config.port << "\n";

	Commands::initAll();

	if (g_config.role == REPLICA)
	{
		int master_sock = Replication::handshake(g_config.master_host, g_config.master_port, g_config.port);
		if (master_sock != -1) {
			g_event_loop.add_fd(master_sock, EPOLLIN, [master_sock](uint32_t events) {
				Replication::handle_master_read(master_sock);
			});
		}
	}

	g_event_loop.add_fd(server_fd, EPOLLIN, [server_fd](uint32_t events) {
		struct sockaddr_in client_addr;
		socklen_t client_addr_len = sizeof(client_addr);
		int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &client_addr_len);
		if (client_fd >= 0) {
			std::cout << "Client " << client_fd << " connected\n";
			if (g_config.requirepass.empty()) {
				Network::g_authenticated[client_fd] = true;
			}
			g_event_loop.add_fd(client_fd, EPOLLIN, [client_fd](uint32_t events) {
				Network::handle_read(client_fd);
			});
		}
	});

	g_event_loop.run();

	close(server_fd);
	return 0;
}
