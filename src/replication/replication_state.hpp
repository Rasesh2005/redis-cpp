#pragma once
#include <vector>
#include <mutex>
#include <condition_variable>
#include <unordered_map>

struct ReplicationState
{
    std::vector<int> replica_fds;
    std::mutex replicas_mutex;

    std::unordered_map<int, int64_t> replica_offsets;
    std::mutex replica_offsets_mutex;
    std::condition_variable replica_offsets_cv;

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
