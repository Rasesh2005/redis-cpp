#pragma once
#include <string>
#include <algorithm>
#include <cctype>

#include <sys/socket.h>

inline std::string to_lowercase(const std::string &str)
{
  std::string lower_str = str;
  std::transform(lower_str.begin(), lower_str.end(), lower_str.begin(),
                 [](unsigned char c)
                 { return std::tolower(c); });
  return lower_str;
}

inline void send_response(int client_fd, const std::string &response)
{
  if (client_fd >= 0)
    send(client_fd, response.c_str(), response.size(), 0);
}
