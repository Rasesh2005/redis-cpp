#include <algorithm>
#include <arpa/inet.h>
#include <cctype>
#include <chrono>
#include <climits>
#include <deque>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <queue>
#include <set>
#include <sstream>
#include <string>
#include <sys/socket.h>
#include <sys/types.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <vector>

#include "global.hpp"
#include "resp_builder.hpp"
using Clock = std::chrono::system_clock;

// Forward declarations
void execute(int client_fd, std::vector<std::string> &args);
void remove_replica(int client_fd);
bool try_handle_replica_ack(int client_fd, const std::vector<std::string> &args);

// Command handler type
using CommandHandler =
    std::function<std::string(int, const std::vector<std::string> &)>;
std::unordered_map<std::string, CommandHandler> command_handlers;

// Helper function to send response
void send_response(int client_fd, const std::string &response)
{
  if (client_fd >= 0)
    send(client_fd, response.c_str(), response.size(), 0);
}

// ============== COMMAND HANDLERS ==============

std::string handle_ping(int client_fd, const std::vector<std::string> &args)
{
  return RESPBuilder::simple_string("PONG");
}

std::string handle_echo(int client_fd, const std::vector<std::string> &args)
{
  std::string response;
  for (int i = 1; i < args.size(); ++i)
  {
    response += RESPBuilder::bulk_string(args[i]);
  }
  return response;
}

std::string handle_set(int client_fd, const std::vector<std::string> &args)
{
  if (args.size() < 3)
  {
    return RESPBuilder::error(
        "ERR wrong number of arguments for 'set' command");
  }

  variables[args[1]].second = args[2];
  if (args.size() == 3)
  {
    variables[args[1]].first = std::chrono::system_clock::time_point::max();
  }
  else
  {
    if (args[3] == "EX")
    {
      variables[args[1]].first =
          Clock::now() + std::chrono::seconds(std::stoi(args[4]));
    }
    else if (args[3] == "PX")
    {
      variables[args[1]].first =
          Clock::now() + std::chrono::milliseconds(std::stoi(args[4]));
    }
  }
  return RESPBuilder::simple_string("OK");
}

std::string handle_get(int client_fd, const std::vector<std::string> &args)
{
  if (args.size() < 2)
  {
    return RESPBuilder::error(
        "ERR wrong number of arguments for 'get' command");
  }

  if (variables.find(args[1]) == variables.end())
  {
    return RESPBuilder::null_bulk_string();
  }

  if (Clock::now() >= variables[args[1]].first)
  {
    variables.erase(args[1]);
    return RESPBuilder::null_bulk_string();
  }

  return RESPBuilder::bulk_string(variables[args[1]].second);
}

std::string handle_incr(int client_fd, const std::vector<std::string> &args)
{
  std::string key = args[1];
  if (variables.find(key) == variables.end())
  {
    variables[key] = {std::chrono::system_clock::time_point::max(), "1"};
    return RESPBuilder::integer(1);
  }

  try
  {
    int val = std::stoi(variables[key].second);
    val++;
    variables[key].second = std::to_string(val);
    return RESPBuilder::integer(val);
  }
  catch (std::exception &e)
  {
    return RESPBuilder::error("ERR value is not an integer or out of range");
  }
}

std::string handle_rpush(int client_fd, const std::vector<std::string> &args)
{
  std::string key = args[1];
  std::deque<std::string> &q = lists[key];
  for (int i = 2; i < args.size(); i++)
  {
    q.push_back(args[i]);
  }

  // Capture the length before waking blocked clients
  int list_length = q.size();

  // Wake up blocked clients
  while (blocks[key].size() && q.size())
  {
    if (Clock::now() >= blocks[key].front().first)
    {
      blocks[key].pop();
      continue;
    }
    std::string response =
        "*2\r\n$" + std::to_string(key.size()) + "\r\n" + key + "\r\n";
    response +=
        "$" + std::to_string(q.front().size()) + "\r\n" + q.front() + "\r\n";
    send_response(blocks[key].front().second, response);
    blocked_clients.erase({blocks[key].front()});
    blocks[key].pop();
    q.pop_front();
  }

  return RESPBuilder::integer(list_length);
}

std::string handle_lpush(int client_fd, const std::vector<std::string> &args)
{
  std::string key = args[1];
  std::deque<std::string> &q = lists[key];
  for (int i = 2; i < args.size(); i++)
  {
    q.push_front(args[i]);
  }

  // Capture the length before waking blocked clients
  int list_length = q.size();

  // Wake up blocked clients
  while (blocks[key].size() && q.size())
  {
    if (Clock::now() >= blocks[key].front().first)
    {
      blocks[key].pop();
      continue;
    }
    std::string response =
        "*2\r\n$" + std::to_string(key.size()) + "\r\n" + key + "\r\n";
    response +=
        "$" + std::to_string(q.front().size()) + "\r\n" + q.front() + "\r\n";
    send_response(blocks[key].front().second, response);
    blocked_clients.erase({blocks[key].front()});
    blocks[key].pop();
    q.pop_front();
  }

  return RESPBuilder::integer(list_length);
}

std::string handle_lrange(int client_fd, const std::vector<std::string> &args)
{
  std::string key = args[1];
  std::deque<std::string> &q = lists[key];
  int len = q.size();
  int start = std::stoi(args[2]);
  int end = std::stoi(args[3]);

  if (start < 0)
    start = std::max(0, len + start);
  if (end < 0)
    end = len + end;
  if (end >= q.size())
    end = q.size() - 1;

  std::vector<std::string> ans;
  for (int i = start; i <= end; i++)
  {
    ans.push_back(q.at(i));
  }

  std::string response = "*" + std::to_string(ans.size()) + "\r\n";
  for (int i = 0; i < (int)ans.size(); i++)
  {
    response += RESPBuilder::bulk_string(ans[i]);
  }
  return response;
}

std::string handle_llen(int client_fd, const std::vector<std::string> &args)
{
  std::string key = args[1];
  std::deque<std::string> &q = lists[key];
  return RESPBuilder::integer(q.size());
}

std::string handle_lpop(int client_fd, const std::vector<std::string> &args)
{
  std::string key = args[1];
  std::deque<std::string> &q = lists[key];

  if (q.size() == 0)
  {
    return RESPBuilder::null_bulk_string();
  }

  if (args.size() == 2)
  {
    std::string result = RESPBuilder::bulk_string(q.front());
    q.pop_front();
    return result;
  }
  else
  {
    int count = std::stoi(args[2]);
    if (count > q.size())
      count = q.size();

    std::vector<std::string> ans;
    for (int i = 0; i < count; i++)
    {
      ans.push_back(q.front());
      q.pop_front();
    }

    std::string response = "*" + std::to_string(ans.size()) + "\r\n";
    for (int i = 0; i < (int)ans.size(); i++)
    {
      response += RESPBuilder::bulk_string(ans[i]);
    }
    return response;
  }
}

std::string handle_blpop(int client_fd, const std::vector<std::string> &args)
{
  std::string key = args[1];
  Clock::time_point exp;

  if (std::stof(args[2]) != 0)
  {
    exp = Clock::now() +
          std::chrono::milliseconds(int(std::stof(args[2]) * 1000));
    blocks[key].push({exp, client_fd});
    blocked_clients.insert({exp, client_fd});
  }
  else
  {
    exp = std::chrono::system_clock::time_point::max();
    blocks[key].push({exp, client_fd});
    blocked_clients.insert({exp, client_fd});
  }

  while (blocked_clients.size() > 0 && Clock::now() < exp)
  {
  }
  if (blocked_clients.contains({exp, client_fd}))
  {
    blocked_clients.erase({exp, client_fd});
    return "*-1\r\n";
  }

  return ""; // Response already sent
}

std::string handle_type(int client_fd, const std::vector<std::string> &args)
{
  std::string key = args[1];
  if (variables.find(key) != variables.end())
  {
    return RESPBuilder::simple_string("string");
  }
  else if (streams.find(key) != streams.end())
  {
    return RESPBuilder::simple_string("stream");
  }
  else
  {
    return RESPBuilder::simple_string("none");
  }
}

std::string handle_xadd(int client_fd, const std::vector<std::string> &args)
{
  std::string key = args[1];
  std::string id = args[2];

  if (id == "*")
  {
    id = std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count()) +
         "-*";
  }

  std::string mss = id.substr(0, id.find_first_of('-'));
  std::string sqs = id.substr(id.find_first_of('-') + 1);

  if (sqs == "*")
  {
    if (streams[key].size() == 0)
    {
      sqs = mss == "0" ? "1" : "0";
    }
    else
    {
      std::string msts = streams[key].back().id.substr(
          0, streams[key].back().id.find_first_of('-'));
      int64_t sqt = std::stoll(streams[key].back().id.substr(
          streams[key].back().id.find_first_of('-') + 1));
      sqs = std::to_string((msts == mss) ? sqt + 1 : 0);
    }
  }

  int64_t ms = std::stoll(mss);
  int64_t sq = std::stoll(sqs);

  if (ms == 0 && sq == 0)
  {
    return RESPBuilder::error(
        "ERR The ID specified in XADD must be greater than 0-0");
  }

  if (streams[key].size())
  {
    int64_t mst = std::stoll(streams[key].back().id.substr(
        0, streams[key].back().id.find_first_of('-')));
    int64_t sqt = std::stoll(streams[key].back().id.substr(
        streams[key].back().id.find_first_of('-') + 1));
    if (mst > ms || (mst == ms && sqt >= sq))
    {
      return RESPBuilder::error("ERR The ID specified in XADD is equal or "
                                "smaller than the target stream top item");
    }
  }

  id = std::to_string(ms) + "-" + std::to_string(sq);
  Stream st;
  st.id = id;
  for (int i = 3; i < args.size(); i += 2)
  {
    st.data.push_back({args[i], args[i + 1]});
  }
  streams[key].push_back(st);

  return RESPBuilder::bulk_string(id);
}

std::string handle_xrange(int client_fd, const std::vector<std::string> &args)
{
  if (args.size() < 4)
  {
    return RESPBuilder::error(
        "ERR wrong number of arguments for 'xrange' command");
  }

  std::string key = args[1];
  std::string start_id = args[2];
  std::string end_id = args[3];

  if (streams.find(key) == streams.end() || streams[key].empty())
  {
    return "*0\r\n";
  }

  if (start_id == "-")
    start_id = streams[key][0].id;
  if (end_id == "+")
    end_id = streams[key].back().id;

  // Parse start_id
  size_t start_dash = start_id.find_first_of('-');
  std::string start_ms_str = start_dash != std::string::npos
                                 ? start_id.substr(0, start_dash)
                                 : start_id;
  std::string start_seq_str =
      start_dash != std::string::npos ? start_id.substr(start_dash + 1) : "";
  int64_t start_ms = std::stoll(start_ms_str);
  int64_t start_seq = start_seq_str.empty() ? 0 : std::stoll(start_seq_str);

  // Parse end_id
  size_t end_dash = end_id.find_first_of('-');
  std::string end_ms_str =
      end_dash != std::string::npos ? end_id.substr(0, end_dash) : end_id;
  std::string end_seq_str =
      end_dash != std::string::npos ? end_id.substr(end_dash + 1) : "";
  int64_t end_ms = std::stoll(end_ms_str);
  int64_t end_seq = end_seq_str.empty() ? LLONG_MAX : std::stoll(end_seq_str);

  std::vector<Stream> matching_entries;
  for (const auto &stream : streams[key])
  {
    size_t dash_pos = stream.id.find_first_of('-');
    int64_t stream_ms = std::stoll(stream.id.substr(0, dash_pos));
    int64_t stream_seq = std::stoll(stream.id.substr(dash_pos + 1));

    bool after_start = (stream_ms > start_ms) ||
                       (stream_ms == start_ms && stream_seq >= start_seq);
    bool before_end =
        (stream_ms < end_ms) || (stream_ms == end_ms && stream_seq <= end_seq);

    if (after_start && before_end)
    {
      matching_entries.push_back(stream);
    }
  }

  std::string response = "*" + std::to_string(matching_entries.size()) + "\r\n";
  for (const auto &entry : matching_entries)
  {
    response += "*2\r\n";
    response += RESPBuilder::bulk_string(entry.id);
    response += "*" + std::to_string(entry.data.size() * 2) + "\r\n";
    for (const auto &kv : entry.data)
    {
      response += RESPBuilder::bulk_string(kv.first);
      response += RESPBuilder::bulk_string(kv.second);
    }
  }
  return response;
}

std::string handle_xread(int client_fd, const std::vector<std::string> &args)
{
  bool blocking = false;
  int64_t block_ms = 0;
  int arg_offset = 1;

  if (args.size() > 1 && to_lowercase(args[1]) == "block")
  {
    blocking = true;
    block_ms = std::stoll(args[2]);
    arg_offset = 3;
  }

  if (args.size() < arg_offset + 1 ||
      to_lowercase(args[arg_offset]) != "streams")
  {
    return RESPBuilder::error(
        "ERR wrong number of arguments for 'xread' command");
  }

  int remaining_args = args.size() - arg_offset - 1;
  int num_streams = remaining_args / 2;
  if (remaining_args % 2 != 0)
  {
    return RESPBuilder::error(
        "ERR wrong number of arguments for 'xread' command");
  }

  std::vector<std::string> stream_keys;
  std::vector<std::string> stream_ids;
  for (int i = 0; i < num_streams; i++)
  {
    stream_keys.push_back(args[arg_offset + 1 + i]);
    stream_ids.push_back(args[arg_offset + 1 + num_streams + i]);
  }

  // Handle $ ID
  for (int i = 0; i < num_streams; i++)
  {
    if (stream_ids[i] == "$")
    {
      if (streams.find(stream_keys[i]) != streams.end() &&
          !streams[stream_keys[i]].empty())
      {
        stream_ids[i] = streams[stream_keys[i]].back().id;
      }
      else
      {
        stream_ids[i] = "0-0";
      }
    }
  }

  // Try to get entries immediately
  auto get_stream_results = [&]()
  {
    std::vector<std::pair<std::string, std::vector<Stream>>> stream_results;
    for (int i = 0; i < num_streams; i++)
    {
      std::string key = stream_keys[i];
      std::string id = stream_ids[i];

      if (streams.find(key) == streams.end() || streams[key].empty())
      {
        continue;
      }

      int l = 0, r = streams[key].size() - 1, idx = streams[key].size();
      while (l <= r)
      {
        int mid = (l + r) / 2;
        if (streams[key][mid].id > id)
        {
          idx = mid;
          r = mid - 1;
        }
        else
        {
          l = mid + 1;
        }
      }

      if (idx < streams[key].size())
      {
        std::vector<Stream> matching_entries;
        for (int j = idx; j < streams[key].size(); j++)
        {
          matching_entries.push_back(streams[key][j]);
        }
        if (!matching_entries.empty())
        {
          stream_results.push_back({key, matching_entries});
        }
      }
    }
    return stream_results;
  };

  auto stream_results = get_stream_results();

  // If we have results, return immediately
  if (!stream_results.empty())
  {
    std::string response = "*" + std::to_string(stream_results.size()) + "\r\n";
    for (const auto &[key, entries] : stream_results)
    {
      response += "*2\r\n";
      response += RESPBuilder::bulk_string(key);
      response += "*" + std::to_string(entries.size()) + "\r\n";
      for (const auto &entry : entries)
      {
        response += "*2\r\n";
        response += RESPBuilder::bulk_string(entry.id);
        response += "*" + std::to_string(entry.data.size() * 2) + "\r\n";
        for (const auto &kv : entry.data)
        {
          response += RESPBuilder::bulk_string(kv.first);
          response += RESPBuilder::bulk_string(kv.second);
        }
      }
    }
    return response;
  }

  // No results available - handle blocking
  if (!blocking)
  {
    return "*0\r\n";
  }

  // Blocking mode
  Clock::time_point expiry;
  if (block_ms == 0)
  {
    expiry = Clock::time_point::max();
  }
  else
  {
    expiry = Clock::now() + std::chrono::milliseconds(block_ms);
  }

  // Register this client as blocked on each stream
  for (int i = 0; i < num_streams; i++)
  {
    BlockedXRead blocked;
    blocked.client_fd = client_fd;
    blocked.expiry = expiry;
    blocked.expected_id = stream_ids[i];
    blocked_xread[stream_keys[i]].push(blocked);
  }

  // Wait for timeout or wake-up
  while (Clock::now() < expiry)
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));

    auto new_results = get_stream_results();
    if (!new_results.empty())
    {
      // Remove from blocked queues
      for (int i = 0; i < num_streams; i++)
      {
        auto &q = blocked_xread[stream_keys[i]];
        std::queue<BlockedXRead> new_q;
        while (!q.empty())
        {
          if (q.front().client_fd != client_fd)
          {
            new_q.push(q.front());
          }
          q.pop();
        }
        blocked_xread[stream_keys[i]] = new_q;
      }

      // Send results
      std::string response = "*" + std::to_string(new_results.size()) + "\r\n";
      for (const auto &[key, entries] : new_results)
      {
        response += "*2\r\n";
        response += RESPBuilder::bulk_string(key);
        response += "*" + std::to_string(entries.size()) + "\r\n";
        for (const auto &entry : entries)
        {
          response += "*2\r\n";
          response += RESPBuilder::bulk_string(entry.id);
          response += "*" + std::to_string(entry.data.size() * 2) + "\r\n";
          for (const auto &kv : entry.data)
          {
            response += RESPBuilder::bulk_string(kv.first);
            response += RESPBuilder::bulk_string(kv.second);
          }
        }
      }
      return response;
    }
  }

  // Timeout expired
  for (int i = 0; i < num_streams; i++)
  {
    auto &q = blocked_xread[stream_keys[i]];
    std::queue<BlockedXRead> new_q;
    while (!q.empty())
    {
      if (q.front().client_fd != client_fd)
      {
        new_q.push(q.front());
      }
      q.pop();
    }
    blocked_xread[stream_keys[i]] = new_q;
  }

  return "*-1\r\n";
}

std::string handle_multi(int client_fd, const std::vector<std::string> &args)
{
  client_txn[client_fd].multi_on = true;
  client_txn[client_fd].client_fd = client_fd;
  client_txn[client_fd].queued_cmd.clear();
  return RESPBuilder::simple_string("OK");
}

std::string handle_exec(int client_fd, const std::vector<std::string> &args)
{
  auto &txn = client_txn[client_fd];
  if (!txn.multi_on)
  {
    return RESPBuilder::error("ERR EXEC without MULTI");
  }

  // Execute all queued commands
  std::vector<std::string> results;
  for (auto &cmd : txn.queued_cmd)
  {
    std::string cmd_name = to_lowercase(cmd[0]);
    auto it = command_handlers.find(cmd_name);
    if (it != command_handlers.end())
    {
      std::string result = it->second(client_fd, cmd);
      results.push_back(result);
    }
    else
    {
      results.push_back(
          RESPBuilder::error("ERR unknown command '" + cmd_name + "'"));
    }
  }

  txn.multi_on = false;
  txn.queued_cmd.clear();

  return RESPBuilder::array(results);
}

std::string handle_discard(int client_fd,
                           const std::vector<std::string> &args)
{
  auto &txn = client_txn[client_fd];
  if (!txn.multi_on)
  {
    return RESPBuilder::error("ERR DISCARD without MULTI");
  }

  txn.multi_on = false;
  txn.queued_cmd.clear();
  return RESPBuilder::simple_string("OK");
}

std::string handle_info(int client_fd, const std::vector<std::string> &args)
{
  std::string res;
  if (role == REPLICA)
  {
    res += "role:slave\n";
    res += "master_host:" + MASTER_HOST + "\n";
    res += "master_port:" + std::to_string(MASTER_PORT) + "\n";
  }
  else
  {
    res += "role:master\n";
    res += "master_replid:" + replid + "\n";
    res += "master_repl_offset:" + std::to_string(repl_offset) + "\n";
  }
  return RESPBuilder::bulk_string(res);
}

// Empty RDB file: REDIS0006 + FE00 (db 0) + FF + 8-byte CRC64 (zeros for no checksum)
// Compatible with Redis 3.0+
static const unsigned char EMPTY_RDB[] = {
    0x52, 0x45, 0x44, 0x49, 0x53, 0x30, 0x30, 0x30,
    0x36, 0xfe, 0x00, 0xff, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00};
static const size_t EMPTY_RDB_LEN = sizeof(EMPTY_RDB);

void propagate_to_replicas(const std::vector<std::string> &args)
{
  if (role != MASTER || args.empty())
    return;
  std::string cmd = RESPBuilder::command_array(args);
  {
    std::lock_guard<std::mutex> lock(replicas_mutex);
    repl_offset += cmd.size();
    for (int fd : replica_fds)
    {
      send(fd, cmd.c_str(), cmd.size(), 0);
    }
  }
}

void remove_replica(int client_fd)
{
  std::lock_guard<std::mutex> lock(replicas_mutex);
  replica_fds.erase(
      std::remove(replica_fds.begin(), replica_fds.end(), client_fd),
      replica_fds.end());
  std::lock_guard<std::mutex> lock2(replica_offsets_mutex);
  replica_offsets.erase(client_fd);
}

bool try_handle_replica_ack(int client_fd, const std::vector<std::string> &args)
{
  if (role != MASTER || args.size() != 3)
    return false;
  std::string cmd0 = to_lowercase(args[0]);
  std::string cmd1 = to_lowercase(args[1]);
  if (cmd0 != "replconf" || cmd1 != "ack")
    return false;
  {
    std::lock_guard<std::mutex> lock(replicas_mutex);
    if (std::find(replica_fds.begin(), replica_fds.end(), client_fd) == replica_fds.end())
      return false;
  }
  int64_t offset = std::stoll(args[2]);
  std::lock_guard<std::mutex> lock(replica_offsets_mutex);
  replica_offsets[client_fd] = offset;
  return true;
}

std::string handle_replconf(int client_fd,
                            const std::vector<std::string> &args)
{
  if (args[1] == "listening-port")
  {
    // replica_ports.push_back(std::stoi(args[2]));
  }
  else if (args[1] == "capa")
  {
  }
  return RESPBuilder::simple_string("OK");
}
std::string handle_wait(int client_fd, const std::vector<std::string> &args)
{
  if (args.size() < 3)
    return RESPBuilder::error("ERR wrong number of arguments for 'wait' command");
  int numreplicas = std::stoi(args[1]);
  int timeout_ms = std::stoi(args[2]);

  {
    std::lock_guard<std::mutex> lock(replicas_mutex);
    int replica_count = replica_fds.size();
    if (replica_count == 0)
      return RESPBuilder::integer(0);

    if (repl_offset == 0)
      return RESPBuilder::integer(replica_count);
  }

  std::string getack_cmd = RESPBuilder::command_array({"REPLCONF", "GETACK", "*"});
  {
    std::lock_guard<std::mutex> lock(replicas_mutex);
    for (int fd : replica_fds)
    {
      send(fd, getack_cmd.c_str(), getack_cmd.size(), 0);
    }
  }

  auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
  int acked = 0;
  while (Clock::now() < deadline)
  {
    {
      std::lock_guard<std::mutex> lock2(replica_offsets_mutex);
      std::lock_guard<std::mutex> lock3(replicas_mutex);
      acked = 0;
      for (int fd : replica_fds)
      {
        auto it = replica_offsets.find(fd);
        if (it != replica_offsets.end() && it->second >= repl_offset)
          acked++;
      }
    }
    if (acked >= numreplicas)
      break;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return RESPBuilder::integer(acked);
}

std::string handle_psync(int client_fd, const std::vector<std::string> &args)
{
  std::string fullresync = "FULLRESYNC " + replid + " 0";
  send_response(client_fd, RESPBuilder::simple_string(fullresync));

  // Send RDB file: $<length>\r\n<binary_contents>
  std::string rdb_msg = "$" + std::to_string(EMPTY_RDB_LEN) + "\r\n";
  send_response(client_fd, rdb_msg);
  send(client_fd, EMPTY_RDB, EMPTY_RDB_LEN, 0);

  {
    std::lock_guard<std::mutex> lock(replicas_mutex);
    replica_fds.push_back(client_fd);
  }
  {
    std::lock_guard<std::mutex> lock(replica_offsets_mutex);
    replica_offsets[client_fd] = 0;
  }
  return ""; // Response already sent
}
// ============== INITIALIZATION ==============

void init_command_handlers()
{
  command_handlers["ping"] = handle_ping;
  command_handlers["echo"] = handle_echo;
  command_handlers["set"] = handle_set;
  command_handlers["get"] = handle_get;
  command_handlers["incr"] = handle_incr;
  command_handlers["rpush"] = handle_rpush;
  command_handlers["lpush"] = handle_lpush;
  command_handlers["lrange"] = handle_lrange;
  command_handlers["llen"] = handle_llen;
  command_handlers["lpop"] = handle_lpop;
  command_handlers["blpop"] = handle_blpop;
  command_handlers["type"] = handle_type;
  command_handlers["xadd"] = handle_xadd;
  command_handlers["xrange"] = handle_xrange;
  command_handlers["xread"] = handle_xread;
  command_handlers["multi"] = handle_multi;
  command_handlers["exec"] = handle_exec;
  command_handlers["discard"] = handle_discard;
  command_handlers["info"] = handle_info;
  command_handlers["replconf"] = handle_replconf;
  command_handlers["psync"] = handle_psync;
  command_handlers["wait"] = handle_wait;
}

// ============== PARSER ==============

void parse_args(const char *command, std::vector<std::string> &arg)
{
  std::istringstream stream(command);
  std::string s;
  stream >> s;
  if (s[0] == '*')
  {
    int len = std::stoi(s.substr(1));
    for (int i = 0; i < len; i++)
    {
      stream >> s;
      if (s[0] == '$')
      {
        int sz = std::stoi(s.substr(1));
        stream >> s;
        arg.push_back(s);
      }
    }
  }
}

// Write commands that need to be propagated to replicas
static const std::set<std::string> WRITE_COMMANDS = {
    "set", "del", "incr", "rpush", "lpush", "lpop", "rpop", "xadd"};

// ============== COMMAND EXECUTION ==============

void execute(int client_fd, std::vector<std::string> &args)
{
  if (args.empty())
    return;

  std::string cmd = to_lowercase(args[0]);

  // Check if we're in a transaction
  auto &txn = client_txn[client_fd];
  if (txn.multi_on && cmd != "exec" && cmd != "discard")
  {
    // Queue the command
    txn.queued_cmd.push_back(args);
    send_response(client_fd, RESPBuilder::simple_string("QUEUED"));
    return;
  }

  // Find and execute command handler
  auto it = command_handlers.find(cmd);
  if (it != command_handlers.end())
  {
    std::string response = it->second(client_fd, args);
    if (!response.empty())
    {
      send_response(client_fd, response);
    }
    if (WRITE_COMMANDS.count(cmd))
    {
      propagate_to_replicas(args);
    }
  }
  else
  {
    send_response(client_fd,
                  RESPBuilder::error("ERR unknown command '" + cmd + "'"));
  }
}

void execute_replica(const std::vector<std::string> &args)
{
  if (args.empty())
    return;
  std::string cmd = to_lowercase(args[0]);
  auto it = command_handlers.find(cmd);
  if (it != command_handlers.end())
  {
    it->second(-1, args);
  }
}
