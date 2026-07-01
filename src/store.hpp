#pragma once
#include <string>
#include <unordered_map>
#include <vector>
#include <list>
#include <set>
#include <unordered_set>
#include <chrono>
#include <optional>
#include <variant>
#include <mutex>
#include <stdexcept>

using Clock     = std::chrono::steady_clock;
using TimePoint = std::chrono::time_point<Clock>;

using RedisString = std::string;
using RedisList   = std::list<std::string>;
using RedisSet    = std::unordered_set<std::string>;
using RedisHash   = std::unordered_map<std::string, std::string>;
using RedisValue  = std::variant<RedisString, RedisList, RedisSet, RedisHash>;

struct Entry {
    RedisValue value;
    std::optional<TimePoint> expires_at = std::nullopt;
    bool is_expired() const {
        if (!expires_at) return false;
        return Clock::now() >= *expires_at;
    }
};

class Store {
public:
    // String
    std::string set(const std::string& key, const std::string& val,
                    std::optional<long long> px_ms = std::nullopt);
    std::optional<std::string> get(const std::string& key);
    long long del(const std::vector<std::string>& keys);
    bool exists(const std::string& key);
    long long incr(const std::string& key);
    long long incrby(const std::string& key, long long delta);
    std::string append_val(const std::string& key, const std::string& val);
    long long strlen_val(const std::string& key);
    std::string getset(const std::string& key, const std::string& val);
    bool setnx(const std::string& key, const std::string& val);
    std::string mset(const std::vector<std::string>& kv);
    std::vector<std::optional<std::string>> mget(const std::vector<std::string>& keys);

    // Expire / TTL
    bool expire(const std::string& key, long long seconds);
    bool pexpire(const std::string& key, long long ms);
    long long ttl(const std::string& key);
    long long pttl(const std::string& key);
    bool persist(const std::string& key);

    // List
    long long lpush(const std::string& key, const std::vector<std::string>& vals);
    long long rpush(const std::string& key, const std::vector<std::string>& vals);
    std::optional<std::string> lpop(const std::string& key);
    std::optional<std::string> rpop(const std::string& key);
    long long llen(const std::string& key);
    std::vector<std::string> lrange(const std::string& key, long long start, long long stop);
    bool lset(const std::string& key, long long index, const std::string& val);
    std::optional<std::string> lindex(const std::string& key, long long index);
    long long lrem(const std::string& key, long long count, const std::string& val);

    // Set
    long long sadd(const std::string& key, const std::vector<std::string>& members);
    long long srem(const std::string& key, const std::vector<std::string>& members);
    bool sismember(const std::string& key, const std::string& member);
    std::vector<std::string> smembers(const std::string& key);
    long long scard(const std::string& key);

    // Hash
    long long hset(const std::string& key, const std::vector<std::string>& kv);
    std::optional<std::string> hget(const std::string& key, const std::string& field);
    long long hdel(const std::string& key, const std::vector<std::string>& fields);
    bool hexists(const std::string& key, const std::string& field);
    std::vector<std::string> hkeys(const std::string& key);
    std::vector<std::string> hvals(const std::string& key);
    std::vector<std::string> hgetall(const std::string& key);
    long long hlen(const std::string& key);

    // Server
    std::string type(const std::string& key);
    long long dbsize();
    void flushall();
    std::vector<std::string> keys(const std::string& pattern);

private:
    std::unordered_map<std::string, Entry> data_;
    mutable std::mutex mu_;

    Entry* get_entry(const std::string& key);
    RedisList& get_or_create_list(const std::string& key);
    RedisSet&  get_or_create_set(const std::string& key);
    RedisHash& get_or_create_hash(const std::string& key);
    bool glob_match(const std::string& pattern, const std::string& str) const;
};
