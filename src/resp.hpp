#pragma once
#include <string>
#include <vector>
#include <stdexcept>
#include <sstream>

namespace resp {

inline std::string simple_string(const std::string& s) { return "+" + s + "\r\n"; }
inline std::string error(const std::string& msg)        { return "-" + msg + "\r\n"; }
inline std::string integer(long long n)                 { return ":" + std::to_string(n) + "\r\n"; }
inline std::string null_bulk()                          { return "$-1\r\n"; }
inline std::string ok()                                 { return simple_string("OK"); }

inline std::string bulk_string(const std::string& s) {
    return "$" + std::to_string(s.size()) + "\r\n" + s + "\r\n";
}

inline std::string array(const std::vector<std::string>& items) {
    std::string out = "*" + std::to_string(items.size()) + "\r\n";
    for (auto& item : items) out += bulk_string(item);
    return out;
}

// Parse one command from buffer starting at pos; advances pos on success.
// Returns empty vector if more data is needed.
inline std::vector<std::string> parse_command(const std::string& buf, size_t& pos) {
    if (pos >= buf.size()) return {};

    // Inline (telnet-friendly)
    if (buf[pos] != '*') {
        size_t end = buf.find("\r\n", pos);
        if (end == std::string::npos) {
            // try plain \n
            end = buf.find('\n', pos);
            if (end == std::string::npos) return {};
        }
        std::string line = buf.substr(pos, end - pos);
        pos = end + (buf[end] == '\r' ? 2 : 1);
        std::vector<std::string> tokens;
        std::istringstream ss(line);
        std::string tok;
        while (ss >> tok) tokens.push_back(tok);
        return tokens;
    }

    // RESP array
    size_t p = pos;
    size_t cr = buf.find("\r\n", p);
    if (cr == std::string::npos) return {};
    long long count = std::stoll(buf.substr(p + 1, cr - p - 1));
    p = cr + 2;

    std::vector<std::string> tokens;
    for (long long i = 0; i < count; ++i) {
        if (p >= buf.size() || buf[p] != '$') return {};
        size_t cr2 = buf.find("\r\n", p);
        if (cr2 == std::string::npos) return {};
        long long len = std::stoll(buf.substr(p + 1, cr2 - p - 1));
        p = cr2 + 2;
        if ((long long)(buf.size() - p) < len + 2) return {};
        tokens.push_back(buf.substr(p, len));
        p += len + 2;
    }
    pos = p;
    return tokens;
}

} // namespace resp
