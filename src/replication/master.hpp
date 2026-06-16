#pragma once
#include <vector>
#include <string>
#include "../common/config.hpp"
#include "../common/utils.hpp"
#include "../replication/replication_state.hpp"
#include "../protocol/resp_builder.hpp"

namespace Replication
{

  inline void propagate_to_replicas(const std::vector<std::string> &args)
  {
    if (g_config.role != MASTER || args.empty())
      return;
    std::string cmd = RESPBuilder::command_array(args);
    {
      std::lock_guard lock(g_replication.replicas_mutex);
      g_config.repl_offset += cmd.size();
      for (int fd : g_replication.replica_fds)
      {
        send(fd, cmd.c_str(), cmd.size(), 0);
      }
    }
  }

  inline void remove_replica(int client_fd)
  {
    std::lock_guard lock(g_replication.replicas_mutex);
    g_replication.replica_fds.erase(
        std::remove(g_replication.replica_fds.begin(), g_replication.replica_fds.end(), client_fd),
        g_replication.replica_fds.end());
    std::lock_guard lock2(g_replication.replica_offsets_mutex);
    g_replication.replica_offsets.erase(client_fd);
  }

  inline bool try_handle_replica_ack(int client_fd, const std::vector<std::string> &args)
  {
    if (g_config.role != MASTER || args.size() != 3)
      return false;
    std::string cmd0 = to_lowercase(args[0]);
    std::string cmd1 = to_lowercase(args[1]);
    if (cmd0 != "replconf" || cmd1 != "ack")
      return false;
    {
      std::lock_guard lock(g_replication.replicas_mutex);
      if (std::find(g_replication.replica_fds.begin(), g_replication.replica_fds.end(), client_fd) == g_replication.replica_fds.end())
        return false;
    }
    int64_t offset = std::stoll(args[2]);
    std::lock_guard lock(g_replication.replica_offsets_mutex);
    g_replication.replica_offsets[client_fd] = offset;
    g_replication.replica_offsets_cv.notify_all();
    return true;
  }

}
