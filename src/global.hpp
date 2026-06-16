#include <algorithm>
#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <queue>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
enum Role
{
	MASTER,
	REPLICA
};

Role role;
std::string MASTER_HOST;
int MASTER_PORT = 0;

std::string replid = "8371b4fb1155b71f4a04d3e1bc3e18c4a990aeeb";
int repl_offset;

using Clock = std::chrono::system_clock;
struct Stream
{
	std::string id;
	std::vector<std::pair<std::string, std::string>> data;
};
std::string to_lowercase(const std::string &str)
{
	std::string lower_str = str;
	std::transform(lower_str.begin(), lower_str.end(), lower_str.begin(),
				   [](unsigned char c)
				   { return std::tolower(c); });
	return lower_str;
}
struct BlockedXRead
{
	int client_fd;
	Clock::time_point expiry;
	std::string expected_id;
};

std::unordered_map<std::string, std::pair<Clock::time_point, std::string>> variables;
std::unordered_map<std::string, std::deque<std::string>> lists;
std::map<std::string, std::vector<Stream>> streams;
std::unordered_map<std::string, std::queue<std::pair<Clock::time_point, int>>> blocks;
std::set<std::pair<Clock::time_point, int>> blocked_clients;
std::unordered_map<std::string, std::queue<BlockedXRead>> blocked_xread;
std::vector<int> replica_ports;
std::vector<int> replica_fds;
std::mutex replicas_mutex;
std::unordered_map<int, int64_t> replica_offsets;
std::mutex replica_offsets_mutex;
class Transaction
{
public:
	bool multi_on = false;
	std::vector<std::vector<std::string>> queued_cmd;
	int client_fd = -1;
};
std::unordered_map<int, Transaction> client_txn;