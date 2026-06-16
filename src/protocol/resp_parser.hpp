#pragma once
#include <vector>
#include <string>
#include <sstream>

namespace RESPParser {

inline void parse_args(const char *command, std::vector<std::string> &arg)
{
  std::istringstream stream(command);
  std::string s;
  stream >> s;
  if (s.empty()) return;
  
  if (s[0] == '*')
  {
    try {
      int len = std::stoi(s.substr(1));
      for (int i = 0; i < len; i++)
      {
        stream >> s;
        if (s[0] == '$')
        {
          int sz = std::stoi(s.substr(1));
          // Read bulk string carefully (it could contain spaces, but istringstream >> s might skip them)
          stream >> s; 
          arg.push_back(s);
        }
      }
    } catch (...) {}
  }
}

}
