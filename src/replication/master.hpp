#pragma once
#include <vector>
#include <string>
#include <algorithm>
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
			g_config.repl_offset += cmd.size();
			for (int fd : g_replication.replica_fds)
			{
				send(fd, cmd.c_str(), cmd.size(), 0);
			}
		}
	}

	inline void remove_replica(int client_fd)
	{
		g_replication.replica_fds.erase(
			std::remove(g_replication.replica_fds.begin(), g_replication.replica_fds.end(), client_fd),
			g_replication.replica_fds.end());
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
			if (std::find(g_replication.replica_fds.begin(), g_replication.replica_fds.end(), client_fd) == g_replication.replica_fds.end())
				return false;
		}
		int64_t offset = std::stoll(args[2]);
		g_replication.replica_offsets[client_fd] = offset;
		
		for (auto it = g_replication.blocked_waits.begin(); it != g_replication.blocked_waits.end();) {
			int acked = 0;
			for (int fd : g_replication.replica_fds) {
				if (g_replication.replica_offsets.count(fd) && g_replication.replica_offsets[fd] >= it->target_offset)
					acked++;
			}
			if (acked >= it->numreplicas) {
				send_response(it->client_fd, RESPBuilder::integer(acked));
				it = g_replication.blocked_waits.erase(it);
			} else {
				++it;
			}
		}

		return true;
	}

}
