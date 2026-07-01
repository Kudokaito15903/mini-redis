#pragma once
#include "store.hpp"
#include "resp.hpp"
#include <algorithm>
#include <cctype>

class CommandHandler {
public:
    explicit CommandHandler(Store& store) : store_(store) {}

    std::string handle(std::vector<std::string> tokens) {
        if (tokens.empty()) return resp::error("ERR empty command");
        std::string cmd = tokens[0];
        std::transform(cmd.begin(), cmd.end(), cmd.begin(), ::toupper);

        try {
            // ── Misc ────────────────────────────────────────────────────────
            if (cmd == "PING")    return tokens.size() > 1 ? resp::bulk_string(tokens[1]) : resp::simple_string("PONG");
            if (cmd == "ECHO")    { need(tokens, 2); return resp::bulk_string(tokens[1]); }
            if (cmd == "QUIT")    return resp::ok();
            if (cmd == "SELECT")  return resp::ok();
            if (cmd == "COMMAND") return resp::ok();

            // ── String ──────────────────────────────────────────────────────
            if (cmd == "SET") {
                need(tokens, 3);
                std::optional<long long> px;
                for (size_t i = 3; i < tokens.size(); ++i) {
                    std::string o = upper(tokens[i]);
                    if ((o == "EX") && i+1 < tokens.size())  { px = std::stoll(tokens[++i]) * 1000; }
                    else if ((o == "PX") && i+1 < tokens.size()) { px = std::stoll(tokens[++i]); }
                }
                return resp::simple_string(store_.set(tokens[1], tokens[2], px));
            }
            if (cmd == "GET")    { need(tokens,2); auto v=store_.get(tokens[1]); return v?resp::bulk_string(*v):resp::null_bulk(); }
            if (cmd == "DEL")    { need(tokens,2); return resp::integer(store_.del({tokens.begin()+1,tokens.end()})); }
            if (cmd == "EXISTS") { need(tokens,2); return resp::integer(store_.exists(tokens[1])?1:0); }
            if (cmd == "INCR")   { need(tokens,2); return resp::integer(store_.incr(tokens[1])); }
            if (cmd == "INCRBY") { need(tokens,3); return resp::integer(store_.incrby(tokens[1],std::stoll(tokens[2]))); }
            if (cmd == "DECR")   { need(tokens,2); return resp::integer(store_.incrby(tokens[1],-1)); }
            if (cmd == "DECRBY") { need(tokens,3); return resp::integer(store_.incrby(tokens[1],-std::stoll(tokens[2]))); }
            if (cmd == "APPEND") { need(tokens,3); return resp::bulk_string(store_.append_val(tokens[1],tokens[2])); }
            if (cmd == "STRLEN") { need(tokens,2); return resp::integer(store_.strlen_val(tokens[1])); }
            if (cmd == "GETSET") { need(tokens,3); return resp::bulk_string(store_.getset(tokens[1],tokens[2])); }
            if (cmd == "SETNX")  { need(tokens,3); return resp::integer(store_.setnx(tokens[1],tokens[2])?1:0); }
            if (cmd == "MSET")   { need(tokens,3); return resp::simple_string(store_.mset({tokens.begin()+1,tokens.end()})); }
            if (cmd == "MGET") {
                need(tokens,2);
                auto res = store_.mget({tokens.begin()+1,tokens.end()});
                std::string out = "*" + std::to_string(res.size()) + "\r\n";
                for (auto& r : res) out += r ? resp::bulk_string(*r) : resp::null_bulk();
                return out;
            }

            // ── Expire / TTL ─────────────────────────────────────────────────
            if (cmd == "EXPIRE")  { need(tokens,3); return resp::integer(store_.expire(tokens[1],std::stoll(tokens[2]))?1:0); }
            if (cmd == "PEXPIRE") { need(tokens,3); return resp::integer(store_.pexpire(tokens[1],std::stoll(tokens[2]))?1:0); }
            if (cmd == "TTL")     { need(tokens,2); return resp::integer(store_.ttl(tokens[1])); }
            if (cmd == "PTTL")    { need(tokens,2); return resp::integer(store_.pttl(tokens[1])); }
            if (cmd == "PERSIST") { need(tokens,2); return resp::integer(store_.persist(tokens[1])?1:0); }

            // ── List ─────────────────────────────────────────────────────────
            if (cmd == "LPUSH")  { need(tokens,3); return resp::integer(store_.lpush(tokens[1],{tokens.begin()+2,tokens.end()})); }
            if (cmd == "RPUSH")  { need(tokens,3); return resp::integer(store_.rpush(tokens[1],{tokens.begin()+2,tokens.end()})); }
            if (cmd == "LPOP")   { need(tokens,2); auto v=store_.lpop(tokens[1]);  return v?resp::bulk_string(*v):resp::null_bulk(); }
            if (cmd == "RPOP")   { need(tokens,2); auto v=store_.rpop(tokens[1]);  return v?resp::bulk_string(*v):resp::null_bulk(); }
            if (cmd == "LLEN")   { need(tokens,2); return resp::integer(store_.llen(tokens[1])); }
            if (cmd == "LRANGE") { need(tokens,4); return resp::array(store_.lrange(tokens[1],std::stoll(tokens[2]),std::stoll(tokens[3]))); }
            if (cmd == "LSET")   { need(tokens,4); store_.lset(tokens[1],std::stoll(tokens[2]),tokens[3]); return resp::ok(); }
            if (cmd == "LINDEX") { need(tokens,3); auto v=store_.lindex(tokens[1],std::stoll(tokens[2])); return v?resp::bulk_string(*v):resp::null_bulk(); }
            if (cmd == "LREM")   { need(tokens,4); return resp::integer(store_.lrem(tokens[1],std::stoll(tokens[2]),tokens[3])); }

            // ── Set ──────────────────────────────────────────────────────────
            if (cmd == "SADD")      { need(tokens,3); return resp::integer(store_.sadd(tokens[1],{tokens.begin()+2,tokens.end()})); }
            if (cmd == "SREM")      { need(tokens,3); return resp::integer(store_.srem(tokens[1],{tokens.begin()+2,tokens.end()})); }
            if (cmd == "SISMEMBER") { need(tokens,3); return resp::integer(store_.sismember(tokens[1],tokens[2])?1:0); }
            if (cmd == "SMEMBERS")  { need(tokens,2); return resp::array(store_.smembers(tokens[1])); }
            if (cmd == "SCARD")     { need(tokens,2); return resp::integer(store_.scard(tokens[1])); }

            // ── Hash ─────────────────────────────────────────────────────────
            if (cmd == "HSET")    { need(tokens,4); return resp::integer(store_.hset(tokens[1],{tokens.begin()+2,tokens.end()})); }
            if (cmd == "HGET")    { need(tokens,3); auto v=store_.hget(tokens[1],tokens[2]); return v?resp::bulk_string(*v):resp::null_bulk(); }
            if (cmd == "HDEL")    { need(tokens,3); return resp::integer(store_.hdel(tokens[1],{tokens.begin()+2,tokens.end()})); }
            if (cmd == "HEXISTS") { need(tokens,3); return resp::integer(store_.hexists(tokens[1],tokens[2])?1:0); }
            if (cmd == "HKEYS")   { need(tokens,2); return resp::array(store_.hkeys(tokens[1])); }
            if (cmd == "HVALS")   { need(tokens,2); return resp::array(store_.hvals(tokens[1])); }
            if (cmd == "HGETALL") { need(tokens,2); return resp::array(store_.hgetall(tokens[1])); }
            if (cmd == "HLEN")    { need(tokens,2); return resp::integer(store_.hlen(tokens[1])); }

            // ── Server ───────────────────────────────────────────────────────
            if (cmd == "TYPE")                    { need(tokens,2); return resp::simple_string(store_.type(tokens[1])); }
            if (cmd == "DBSIZE")                  { return resp::integer(store_.dbsize()); }
            if (cmd == "FLUSHALL" || cmd == "FLUSHDB") { store_.flushall(); return resp::ok(); }
            if (cmd == "KEYS")                    { return resp::array(store_.keys(tokens.size()>1?tokens[1]:"*")); }
            if (cmd == "INFO")                    {
                std::string info = "# Server\r\nredis_version:7.0.0-mini\r\n"
                                   "# Keyspace\r\ndb0:keys=" + std::to_string(store_.dbsize()) + "\r\n";
                return resp::bulk_string(info);
            }

            return resp::error("ERR unknown command '" + tokens[0] + "'");
        } catch (const std::exception& ex) {
            return resp::error(ex.what());
        }
    }

private:
    Store& store_;

    static void need(const std::vector<std::string>& t, size_t n) {
        if (t.size() < n) throw std::runtime_error("ERR wrong number of arguments for '" + t[0] + "' command");
    }
    static std::string upper(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), ::toupper); return s;
    }
};
