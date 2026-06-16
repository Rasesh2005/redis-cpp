#include "../common/utils.hpp"
#include "../core/database.hpp"
#include "../protocol/resp_builder.hpp"
#include "handler.hpp"
#include "../core/transaction.hpp"
#include "../network/event_loop.hpp"
#include <climits>

namespace Commands
{

	std::string handle_xadd(int client_fd, const std::vector<std::string> &args)
	{
		if (args.size() < 3)
			return RESPBuilder::error(
				"ERR wrong number of arguments for 'xadd' command");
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
			if (g_db.streams[key].size() == 0)
			{
				sqs = mss == "0" ? "1" : "0";
			}
			else
			{
				std::string msts = g_db.streams[key].back().id.substr(
					0, g_db.streams[key].back().id.find_first_of('-'));
				int64_t sqt = std::stoll(g_db.streams[key].back().id.substr(
					g_db.streams[key].back().id.find_first_of('-') + 1));
				sqs = std::to_string((msts == mss) ? sqt + 1 : 0);
			}
		}

		int64_t ms = std::stoll(mss);
		int64_t sq = std::stoll(sqs);

		if (ms == 0 && sq == 0)
			return RESPBuilder::error(
				"ERR The ID specified in XADD must be greater than 0-0");

		if (g_db.streams[key].size())
		{
			int64_t mst = std::stoll(g_db.streams[key].back().id.substr(
				0, g_db.streams[key].back().id.find_first_of('-')));
			int64_t sqt = std::stoll(g_db.streams[key].back().id.substr(
				g_db.streams[key].back().id.find_first_of('-') + 1));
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
			st.data.push_back({args[i], args[i + 1]});
		g_db.streams[key].push_back(st);
		
		g_transactions.mark_dirty(key);

		// Check blocked xread clients
		if (g_db.blocked_xread.count(key)) {
			int size = g_db.blocked_xread[key].size();
			for (int i = 0; i < size; ++i) {
				auto b = g_db.blocked_xread[key].front();
				g_db.blocked_xread[key].pop();
				if (Clock::now() >= b.expiry) continue;
				if (id > b.expected_id) {
					// Build and send response
					std::string res = "*1\r\n*2\r\n" + RESPBuilder::bulk_string(key) + "*1\r\n*2\r\n" + RESPBuilder::bulk_string(id) + "*" + std::to_string(st.data.size() * 2) + "\r\n";
					for (const auto &kv : st.data) res += RESPBuilder::bulk_string(kv.first) + RESPBuilder::bulk_string(kv.second);
					send_response(b.client_fd, res);
				} else {
					g_db.blocked_xread[key].push(b);
				}
			}
		}

		return RESPBuilder::bulk_string(id);
	}

	std::string handle_xrange(int client_fd, const std::vector<std::string> &args)
	{
		if (args.size() < 4)
			return RESPBuilder::error(
				"ERR wrong number of arguments for 'xrange' command");
		std::string key = args[1];
		std::string start_id = args[2];
		std::string end_id = args[3];

		if (g_db.streams.find(key) == g_db.streams.end() || g_db.streams[key].empty())
			return "*0\r\n";

		if (start_id == "-")
			start_id = g_db.streams[key][0].id;
		if (end_id == "+")
			end_id = g_db.streams[key].back().id;

		auto parse_id = [](const std::string &full_id)
		{
			size_t dash = full_id.find_first_of('-');
			int64_t ms = std::stoll(dash != std::string::npos ? full_id.substr(0, dash)
															  : full_id);
			int64_t seq =
				(dash != std::string::npos) ? std::stoll(full_id.substr(dash + 1)) : 0;
			return std::make_pair(ms, seq);
		};

		auto [start_ms, start_seq] = parse_id(start_id);
		auto [end_ms, end_seq] = parse_id(end_id);
		if (end_id.find('-') == std::string::npos && end_id != "+")
			end_seq = LLONG_MAX;

		std::vector<Stream> matches;
		for (const auto &stream : g_db.streams[key])
		{
			auto [sms, ssq] = parse_id(stream.id);
			bool after = (sms > start_ms) || (sms == start_ms && ssq >= start_seq);
			bool before = (sms < end_ms) || (sms == end_ms && ssq <= end_seq);
			if (after && before)
				matches.push_back(stream);
		}

		std::string response = "*" + std::to_string(matches.size()) + "\r\n";
		for (const auto &entry : matches)
		{
			response += "*2\r\n" + RESPBuilder::bulk_string(entry.id) + "*" +
						std::to_string(entry.data.size() * 2) + "\r\n";
			for (const auto &kv : entry.data)
			{
				response += RESPBuilder::bulk_string(kv.first) +
							RESPBuilder::bulk_string(kv.second);
			}
		}
		return response;
	}

	std::string handle_xread(int client_fd, const std::vector<std::string> &args)
	{
		bool blocking = false;
		int64_t timeout = 0;
		int offset = 1;

		if (args.size() > 1 && to_lowercase(args[1]) == "block")
		{
			blocking = true;
			timeout = std::stoll(args[2]);
			offset = 3;
		}

		if (args.size() < offset + 1 || to_lowercase(args[offset]) != "streams")
			return RESPBuilder::error("ERR syntax error");

		int num_streams = (args.size() - offset - 1) / 2;
		std::vector<std::string> keys, ids;
		for (int i = 0; i < num_streams; i++)
		{
			keys.push_back(args[offset + 1 + i]);
			ids.push_back(args[offset + 1 + num_streams + i]);
		}

		{
			for (int i = 0; i < num_streams; i++)
			{
				if (ids[i] == "$" && g_db.streams.count(keys[i]) &&
					!g_db.streams[keys[i]].empty())
					ids[i] = g_db.streams[keys[i]].back().id;
				else if (ids[i] == "$")
					ids[i] = "0-0";
			}
		}

		auto get_results = [&]()
		{
			std::vector<std::pair<std::string, std::vector<Stream>>> res;
			for (int i = 0; i < num_streams; i++)
			{
				if (!g_db.streams.count(keys[i]))
					continue;
				std::vector<Stream> matches;
				for (const auto &s : g_db.streams[keys[i]])
					if (s.id > ids[i])
						matches.push_back(s);
				if (!matches.empty())
					res.push_back({keys[i], matches});
			}
			return res;
		};

		auto build_response =
			[](const std::vector<std::pair<std::string, std::vector<Stream>>>
				   &results)
		{
			if (results.empty())
				return std::string("*0\r\n");
			std::string res = "*" + std::to_string(results.size()) + "\r\n";
			for (const auto &[key, entries] : results)
			{
				res += "*2\r\n" + RESPBuilder::bulk_string(key) + "*" +
					   std::to_string(entries.size()) + "\r\n";
				for (const auto &e : entries)
				{
					res += "*2\r\n" + RESPBuilder::bulk_string(e.id) + "*" +
						   std::to_string(e.data.size() * 2) + "\r\n";
					for (const auto &kv : e.data)
						res += RESPBuilder::bulk_string(kv.first) +
							   RESPBuilder::bulk_string(kv.second);
				}
			}
			return res;
		};

		auto results = get_results();
		if (!results.empty())
			return build_response(results);
		if (!blocking)
			return "*0\r\n";

		Clock::time_point expiry =
			(timeout == 0) ? Clock::time_point::max()
						   : Clock::now() + std::chrono::milliseconds(timeout);

		for (int i = 0; i < num_streams; i++)
			g_db.blocked_xread[keys[i]].push({client_fd, expiry, ids[i]});

		if (timeout != 0) {
			g_event_loop.add_timer(timeout, [client_fd, keys, num_streams]() {
				bool still_blocked = false;
				for (int i = 0; i < num_streams; i++) {
					int size = g_db.blocked_xread[keys[i]].size();
					for (int j = 0; j < size; ++j) {
						auto b = g_db.blocked_xread[keys[i]].front();
						g_db.blocked_xread[keys[i]].pop();
						if (b.client_fd == client_fd) {
							still_blocked = true;
						} else {
							g_db.blocked_xread[keys[i]].push(b);
						}
					}
				}
				if (still_blocked) {
					send_response(client_fd, "*-1\r\n");
				}
			});
		}

		return "";
	}

	void registerStream()
	{
		g_registry.registerHandler("xadd", handle_xadd, true);
		g_registry.registerHandler("xrange", handle_xrange);
		g_registry.registerHandler("xread", handle_xread);
	}

} // namespace Commands
