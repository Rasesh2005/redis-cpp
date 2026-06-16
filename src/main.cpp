#include "parser.hpp"
#include "replica.hpp"
#include <arpa/inet.h>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <netdb.h>
#include <string>
#include <sys/socket.h>
#include <sys/types.h>
#include <thread>
#include <unistd.h>
#include <vector>
void handle_client(int client_fd) {
  std::cout << "Client " << client_fd << " connected\n";

  std::string buffer;
  char temp[1024];

  while (true) {
    ssize_t bytes = recv(client_fd, temp, sizeof(temp), 0);

    if (bytes <= 0)
      break;
    if (bytes < (ssize_t)sizeof(temp))
      temp[bytes] = '\0';
    std::vector<std::string> args;
    parse_args(temp, args);
    if (try_handle_replica_ack(client_fd, args))
      continue;
    execute(client_fd, args);
  }
  remove_replica(client_fd);
  std::cout << "Exiting Client: " << client_fd << std::endl;
  close(client_fd);
}
int main(int argc, char **argv) {
  // Flush after every std::cout / std::cerr
  std::cout << std::unitbuf;
  std::cerr << std::unitbuf;

  int server_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (server_fd < 0) {
    std::cerr << "Failed to create server socket\n";
    return 1;
  }

  // Since the tester restarts your program quite often, setting SO_REUSEADDR
  // ensures that we don't run into 'Address already in use' errors
  int reuse = 1;
  if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) <
      0) {
    std::cerr << "setsockopt failed\n";
    return 1;
  }
  int PORT = 6379;
  for (int i = 1; i < argc; i++) {
    std::string arg = argv[i];

    if (arg == "--port") {
      if (i + 1 < argc) {
        PORT = std::stoi(argv[++i]);
      } else {
        std::cerr << "Error: --port requires a value\n";
        return 1;
      }
    } else if (arg == "--replicaof") {
      if (i + 1 < argc) {
        role = REPLICA;

        std::istringstream iss(argv[++i]);
        iss >> MASTER_HOST >> MASTER_PORT;

        if (MASTER_HOST.empty() || MASTER_PORT == 0) {
          std::cerr << "Error: --replicaof requires \"<host> <port>\"\n";
          return 1;
        }
      } else {
        std::cerr << "Error: --replicaof requires a value\n";
        return 1;
      }
    } else {
      std::cerr << "Unknown argument: " << arg << "\n";
      return 1;
    }
  }
  struct sockaddr_in server_addr;
  server_addr.sin_family = AF_INET;
  server_addr.sin_addr.s_addr = INADDR_ANY;
  server_addr.sin_port = htons(PORT);

  if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) !=
      0) {
    std::cerr << "Failed to bind to port " + std::to_string(PORT) + "\n";
    return 1;
  }

  int connection_backlog = 5;
  if (listen(server_fd, connection_backlog) != 0) {
    std::cerr << "listen failed\n";
    return 1;
  }

  struct sockaddr_in client_addr;
  int client_addr_len = sizeof(client_addr);
  std::cout << "Waiting for a client to connect...\n";

  // You can use print statements as follows for debugging, they'll be visible
  // when running tests.
  std::cout << "Logs from your program will appear here!\n";

  // Initialize command handlers
  init_command_handlers();
  if (role == REPLICA) {
    std::thread(replica_handshake, MASTER_HOST, MASTER_PORT, PORT).detach();
  }

  while (true) {
    // Uncomment the code below to pass the first stage
    int client_fd = accept(server_fd, (struct sockaddr *)&client_addr,
                           (socklen_t *)&client_addr_len);
    std::thread client_thread(handle_client, client_fd);
    client_thread.detach();
  }
  close(server_fd);

  return 0;
}
