#include "store.hpp"
#include <algorithm>
#include <fnmatch.h>

// ── helpers ──────────────────────────────────────────────────────────────────

Entry* Store::get_entry(const std::string& key) {
    auto it = data_.find(key);
    if (it == data_.end()) return nullptr;
    if (it->second.is_expired()) { data_.erase(it); return nullptr; }
    return &it->second;
}

RedisList& Store::get_or_create_list(const std::string& key) {
    auto* e = get_entry(key);
    if (!e) { data_[key] = Entry{RedisList{}}; return std::get<RedisList>(data_[key].value); }
    if (!std::holds_alternative<RedisList>(e->value))
        throw std::runtime_error("WRONGTYPE Operation against a key holding the wrong kind of value");
    return std::get<RedisList>(e->value);
}

RedisSet& Store::get_or_create_set(const std::string& key) {
    auto* e = get_entry(key);
    if (!e) { data_[key] = Entry{RedisSet{}}; return std::get<RedisSet>(data_[key].value); }
    if (!std::holds_alternative<RedisSet>(e->value))
        throw std::runtime_error("WRONGTYPE Operation against a key holding the wrong kind of value");
    return std::get<RedisSet>(e->value);
}

RedisHash& Store::get_or_create_hash(const std::string& key) {
    auto* e = get_entry(key);
    if (!e) { data_[key] = Entry{RedisHash{}}; return std::get<RedisHash>(data_[key].value); }
    if (!std::holds_alternative<RedisHash>(e->value))
        throw std::runtime_error("WRONGTYPE Operation against a key holding the wrong kind of value");
    return std::get<RedisHash>(e->value);
}

bool Store::glob_match(const std::string& pattern, const std::string& str) const {
    return fnmatch(pattern.c_str(), str.c_str(), 0) == 0;
}

// ── String ───────────────────────────────────────────────────────────────────

std::string Store::set(const std::string& key, const std::string& val,
                       std::optional<long long> px_ms) {
    std::lock_guard<std::mutex> lock(mu_);
    Entry e; e.value = val;
    if (px_ms) e.expires_at = Clock::now() + std::chrono::milliseconds(*px_ms);
    data_[key] = std::move(e);
    return "OK";
}

std::optional<std::string> Store::get(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return std::nullopt;
    if (!std::holds_alternative<RedisString>(e->value))
        throw std::runtime_error("WRONGTYPE Operation against a key holding the wrong kind of value");
    return std::get<RedisString>(e->value);
}

long long Store::del(const std::vector<std::string>& keys) {
    std::lock_guard<std::mutex> lock(mu_);
    long long n = 0;
    for (auto& k : keys) {
        auto it = data_.find(k);
        if (it != data_.end() && !it->second.is_expired()) { data_.erase(it); ++n; }
    }
    return n;
}

bool Store::exists(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    return get_entry(key) != nullptr;
}

long long Store::incr(const std::string& key) { return incrby(key, 1); }

long long Store::incrby(const std::string& key, long long delta) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    long long val = 0;
    if (e) {
        if (!std::holds_alternative<RedisString>(e->value))
            throw std::runtime_error("WRONGTYPE Operation against a key holding the wrong kind of value");
        try { val = std::stoll(std::get<RedisString>(e->value)); }
        catch (...) { throw std::runtime_error("ERR value is not an integer or out of range"); }
        std::get<RedisString>(e->value) = std::to_string(val + delta);
    } else {
        data_[key] = Entry{std::to_string(delta)};
    }
    return val + delta;
}

std::string Store::append_val(const std::string& key, const std::string& val) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) { data_[key] = Entry{val}; return std::to_string(val.size()); }
    if (!std::holds_alternative<RedisString>(e->value))
        throw std::runtime_error("WRONGTYPE Operation against a key holding the wrong kind of value");
    auto& s = std::get<RedisString>(e->value); s += val;
    return std::to_string(s.size());
}

long long Store::strlen_val(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return 0;
    if (!std::holds_alternative<RedisString>(e->value))
        throw std::runtime_error("WRONGTYPE Operation against a key holding the wrong kind of value");
    return (long long)std::get<RedisString>(e->value).size();
}

std::string Store::getset(const std::string& key, const std::string& val) {
    std::lock_guard<std::mutex> lock(mu_);
    std::string old;
    auto* e = get_entry(key);
    if (e) {
        if (!std::holds_alternative<RedisString>(e->value))
            throw std::runtime_error("WRONGTYPE Operation against a key holding the wrong kind of value");
        old = std::get<RedisString>(e->value);
    }
    data_[key] = Entry{val};
    return old;
}

bool Store::setnx(const std::string& key, const std::string& val) {
    std::lock_guard<std::mutex> lock(mu_);
    if (get_entry(key)) return false;
    data_[key] = Entry{val}; return true;
}

std::string Store::mset(const std::vector<std::string>& kv) {
    std::lock_guard<std::mutex> lock(mu_);
    for (size_t i = 0; i + 1 < kv.size(); i += 2) data_[kv[i]] = Entry{kv[i+1]};
    return "OK";
}

std::vector<std::optional<std::string>> Store::mget(const std::vector<std::string>& keys) {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<std::optional<std::string>> res;
    for (auto& k : keys) {
        auto* e = get_entry(k);
        if (!e || !std::holds_alternative<RedisString>(e->value)) res.push_back(std::nullopt);
        else res.push_back(std::get<RedisString>(e->value));
    }
    return res;
}

// ── Expire / TTL ─────────────────────────────────────────────────────────────

bool Store::expire(const std::string& key, long long seconds) {
    return pexpire(key, seconds * 1000);
}

bool Store::pexpire(const std::string& key, long long ms) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return false;
    e->expires_at = Clock::now() + std::chrono::milliseconds(ms);
    return true;
}

long long Store::ttl(const std::string& key) {
    long long p = pttl(key);
    if (p < 0) return p;
    return (p + 999) / 1000;
}

long long Store::pttl(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = data_.find(key);
    if (it == data_.end()) return -2;
    if (it->second.is_expired()) { data_.erase(it); return -2; }
    if (!it->second.expires_at) return -1;
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        *it->second.expires_at - Clock::now()).count();
    return ms > 0 ? ms : 0;
}

bool Store::persist(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e || !e->expires_at) return false;
    e->expires_at.reset(); return true;
}

// ── List ─────────────────────────────────────────────────────────────────────

long long Store::lpush(const std::string& key, const std::vector<std::string>& vals) {
    std::lock_guard<std::mutex> lock(mu_);
    auto& l = get_or_create_list(key);
    for (auto& v : vals) l.push_front(v);
    return (long long)l.size();
}

long long Store::rpush(const std::string& key, const std::vector<std::string>& vals) {
    std::lock_guard<std::mutex> lock(mu_);
    auto& l = get_or_create_list(key);
    for (auto& v : vals) l.push_back(v);
    return (long long)l.size();
}

std::optional<std::string> Store::lpop(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return std::nullopt;
    auto& l = std::get<RedisList>(e->value);
    if (l.empty()) return std::nullopt;
    auto v = l.front(); l.pop_front();
    if (l.empty()) data_.erase(key);
    return v;
}

std::optional<std::string> Store::rpop(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return std::nullopt;
    auto& l = std::get<RedisList>(e->value);
    if (l.empty()) return std::nullopt;
    auto v = l.back(); l.pop_back();
    if (l.empty()) data_.erase(key);
    return v;
}

long long Store::llen(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return 0;
    return (long long)std::get<RedisList>(e->value).size();
}

std::vector<std::string> Store::lrange(const std::string& key, long long start, long long stop) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return {};
    auto& l = std::get<RedisList>(e->value);
    long long len = (long long)l.size();
    if (start < 0) start = std::max(0LL, len + start);
    if (stop < 0)  stop  = len + stop;
    stop = std::min(stop, len - 1);
    if (start > stop) return {};
    std::vector<std::string> res;
    auto it = l.begin(); std::advance(it, start);
    for (long long i = start; i <= stop && it != l.end(); ++i, ++it) res.push_back(*it);
    return res;
}

bool Store::lset(const std::string& key, long long idx, const std::string& val) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) throw std::runtime_error("ERR no such key");
    auto& l = std::get<RedisList>(e->value);
    long long len = (long long)l.size();
    if (idx < 0) idx = len + idx;
    if (idx < 0 || idx >= len) throw std::runtime_error("ERR index out of range");
    auto it = l.begin(); std::advance(it, idx); *it = val;
    return true;
}

std::optional<std::string> Store::lindex(const std::string& key, long long idx) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return std::nullopt;
    auto& l = std::get<RedisList>(e->value);
    long long len = (long long)l.size();
    if (idx < 0) idx = len + idx;
    if (idx < 0 || idx >= len) return std::nullopt;
    auto it = l.begin(); std::advance(it, idx);
    return *it;
}

long long Store::lrem(const std::string& key, long long count, const std::string& val) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return 0;
    auto& l = std::get<RedisList>(e->value);
    long long removed = 0;
    if (count >= 0) {
        for (auto it = l.begin(); it != l.end() && (count == 0 || removed < count); )
            if (*it == val) { it = l.erase(it); ++removed; } else ++it;
    } else {
        long long abs_c = -count;
        for (auto it = l.end(); it != l.begin() && removed < abs_c; ) {
            --it;
            if (*it == val) { it = l.erase(it); ++removed; }
        }
    }
    return removed;
}

// ── Set ──────────────────────────────────────────────────────────────────────

long long Store::sadd(const std::string& key, const std::vector<std::string>& members) {
    std::lock_guard<std::mutex> lock(mu_);
    auto& s = get_or_create_set(key);
    long long added = 0;
    for (auto& m : members) if (s.insert(m).second) ++added;
    return added;
}

long long Store::srem(const std::string& key, const std::vector<std::string>& members) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return 0;
    auto& s = std::get<RedisSet>(e->value);
    long long n = 0;
    for (auto& m : members) n += s.erase(m);
    return n;
}

bool Store::sismember(const std::string& key, const std::string& member) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return false;
    return std::get<RedisSet>(e->value).count(member) > 0;
}

std::vector<std::string> Store::smembers(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return {};
    auto& s = std::get<RedisSet>(e->value);
    return {s.begin(), s.end()};
}

long long Store::scard(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return 0;
    return (long long)std::get<RedisSet>(e->value).size();
}

// ── Hash ─────────────────────────────────────────────────────────────────────

long long Store::hset(const std::string& key, const std::vector<std::string>& kv) {
    std::lock_guard<std::mutex> lock(mu_);
    auto& h = get_or_create_hash(key);
    long long added = 0;
    for (size_t i = 0; i + 1 < kv.size(); i += 2) {
        if (!h.count(kv[i])) ++added;
        h[kv[i]] = kv[i+1];
    }
    return added;
}

std::optional<std::string> Store::hget(const std::string& key, const std::string& field) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return std::nullopt;
    auto& h = std::get<RedisHash>(e->value);
    auto it = h.find(field);
    if (it == h.end()) return std::nullopt;
    return it->second;
}

long long Store::hdel(const std::string& key, const std::vector<std::string>& fields) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return 0;
    auto& h = std::get<RedisHash>(e->value);
    long long n = 0;
    for (auto& f : fields) n += h.erase(f);
    return n;
}

bool Store::hexists(const std::string& key, const std::string& field) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return false;
    return std::get<RedisHash>(e->value).count(field) > 0;
}

std::vector<std::string> Store::hkeys(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return {};
    std::vector<std::string> res;
    for (auto& [k, v] : std::get<RedisHash>(e->value)) res.push_back(k);
    return res;
}

std::vector<std::string> Store::hvals(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return {};
    std::vector<std::string> res;
    for (auto& [k, v] : std::get<RedisHash>(e->value)) res.push_back(v);
    return res;
}

std::vector<std::string> Store::hgetall(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return {};
    std::vector<std::string> res;
    for (auto& [k, v] : std::get<RedisHash>(e->value)) { res.push_back(k); res.push_back(v); }
    return res;
}

long long Store::hlen(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return 0;
    return (long long)std::get<RedisHash>(e->value).size();
}

// ── Server ───────────────────────────────────────────────────────────────────

std::string Store::type(const std::string& key) {
    std::lock_guard<std::mutex> lock(mu_);
    auto* e = get_entry(key);
    if (!e) return "none";
    if (std::holds_alternative<RedisString>(e->value)) return "string";
    if (std::holds_alternative<RedisList>(e->value))   return "list";
    if (std::holds_alternative<RedisSet>(e->value))    return "set";
    if (std::holds_alternative<RedisHash>(e->value))   return "hash";
    return "unknown";
}

long long Store::dbsize() {
    std::lock_guard<std::mutex> lock(mu_);
    long long n = 0;
    for (auto& [k, v] : data_) if (!v.is_expired()) ++n;
    return n;
}

void Store::flushall() {
    std::lock_guard<std::mutex> lock(mu_);
    data_.clear();
}

std::vector<std::string> Store::keys(const std::string& pattern) {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<std::string> res;
    for (auto& [k, v] : data_)
        if (!v.is_expired() && glob_match(pattern, k)) res.push_back(k);
    return res;
}
