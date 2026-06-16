#ifndef RESP_BUILDER_HPP
#define RESP_BUILDER_HPP

#include <string>
#include <vector>

class RESPBuilder
{
public:
    static std::string simple_string(const std::string &str)
    {
        return "+" + str + "\r\n";
    }

    static std::string error(const std::string &msg)
    {
        return "-" + msg + "\r\n";
    }

    static std::string integer(int64_t num)
    {
        return ":" + std::to_string(num) + "\r\n";
    }

    static std::string bulk_string(const std::string &str)
    {
        if (str.empty())
            return "$0\r\n\r\n";
        std::string result;
        result.reserve(1 + 20 + 2 + str.size() + 2);
        result = "$";
        result += std::to_string(str.size());
        result += "\r\n";
        result += str;
        result += "\r\n";
        return result;
    }

    static std::string null_bulk_string()
    {
        return "$-1\r\n";
    }

    static std::string null_array()
    {
        return "*-1\r\n";
    }

    static std::string array(const std::vector<std::string> &elements)
    {
        std::string result;
        result.reserve(16 + elements.size() * 16);
        result = "*";
        result += std::to_string(elements.size());
        result += "\r\n";
        for (const auto &elem : elements)
        {
            result += elem;
        }
        return result;
    }

    static std::string command_array(const std::vector<std::string> &args)
    {
        std::string result = "*" + std::to_string(args.size()) + "\r\n";
        for (const auto &arg : args)
        {
            result += bulk_string(arg);
        }
        return result;
    }
};

#endif