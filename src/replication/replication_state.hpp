#pragma once
#include <vector>
#include <mutex>
#include <condition_variable>
#include <unordered_map>

#include <chrono>

using Clock = std::chrono::system_clock;

struct BlockedWait {
    int client_fd;
    int numreplicas;
    int64_t target_offset;
    Clock::time_point expiry;
    uint64_t wait_id;
};

struct ReplicationState
{
    std::vector<int> replica_fds;
    std::unordered_map<int, int64_t> replica_offsets;
    std::vector<BlockedWait> blocked_waits;

    static ReplicationState &getInstance()
    {
        static ReplicationState instance;
        return instance;
    }

private:
    ReplicationState() = default;
};

// Global shorthand
inline ReplicationState &g_replication = ReplicationState::getInstance();
