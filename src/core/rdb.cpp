#include "rdb.hpp"
#include "database.hpp"
#include <fstream>
#include <iostream>
#include <cstdint>
#include <arpa/inet.h> // for ntohl

namespace Storage {

// Helper to read exactly n bytes
bool read_exact(std::ifstream& f, char* buf, size_t n) {
    if (n == 0) return true;
    f.read(buf, n);
    return (size_t) f.gcount() == n;
}

uint64_t decode_length(std::ifstream& f, bool& is_special) {
    unsigned char b;
    if (!read_exact(f, (char*)&b, 1)) return 0;
    
    unsigned char type = (b & 0xC0) >> 6;
    is_special = false;
    
    if (type == 0x00) { // 6 bits
        return b & 0x3F;
    } else if (type == 0x01) { // 14 bits
        unsigned char b2;
        if (!read_exact(f, (char*)&b2, 1)) return 0;
        return ((b & 0x3F) << 8) | b2;
    } else if (type == 0x02) { // 4 bytes (Big Endian)
        uint32_t len;
        if (!read_exact(f, (char*)&len, 4)) return 0;
        return ntohl(len);
    } else if (type == 0x03) { // Special format
        is_special = true;
        return b & 0x3F;
    }
    return 0;
}

std::string read_string(std::ifstream& f) {
    bool is_special;
    uint64_t len = decode_length(f, is_special);
    if (is_special) {
        if (len == 0x00) { // 8-bit integer
            int8_t val;
            read_exact(f, (char*)&val, 1);
            return std::to_string(val);
        } else if (len == 0x01) { // 16-bit integer (Little Endian)
            int16_t val;
            read_exact(f, (char*)&val, 2);
            return std::to_string(val);
        } else if (len == 0x02) { // 32-bit integer (Little Endian)
            int32_t val;
            read_exact(f, (char*)&val, 4);
            return std::to_string(val);
        }
        return "";
    }
    std::string s(len, '\0');
    read_exact(f, &s[0], len);
    return s;
}

void load_rdb(const std::string& directory, const std::string& filename) {
    if (directory.empty() || filename.empty()) return;
    
    std::string path;
    if (directory.back() == '/') path = directory + filename;
    else path = directory + "/" + filename;

    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return;

    // Skip header (REDISXXXX)
    char header[9];
    if (!read_exact(f, header, 9)) return;

    std::lock_guard lock(g_db.variables_mutex);

    unsigned char byte;
    while (f.read((char*)&byte, 1)) {
        if (byte == 0xFF) break; // EOF
        
        if (byte == 0xFA) { // Metadata
            read_string(f); // Key
            read_string(f); // Value
            continue;
        }
        
        if (byte == 0xFE) { // DB Select
            bool dummy; decode_length(f, dummy);
            continue;
        }
        
        if (byte == 0xFB) { // HT Size
            bool dummy;
            decode_length(f, dummy); // main ht size
            decode_length(f, dummy); // expire ht size
            continue;
        }
        
        Clock::time_point expiry = Clock::time_point::max();
        if (byte == 0xFD) { // Expiry in seconds
            uint32_t t;
            read_exact(f, (char*)&t, 4);
            expiry = Clock::from_time_t(t);
            if (!f.read((char*)&byte, 1)) break; // Read type
        } else if (byte == 0xFC) { // Expiry in ms
            uint64_t t;
            read_exact(f, (char*)&t, 8);
            expiry = Clock::time_point(std::chrono::milliseconds(t));
            if (!f.read((char*)&byte, 1)) break; // Read type
        }
        
        if (byte == 0) { // String
            std::string key = read_string(f);
            std::string val = read_string(f);
            g_db.variables[key] = {expiry, val};
        } else {
            read_string(f); 
        }
    }
}
}
