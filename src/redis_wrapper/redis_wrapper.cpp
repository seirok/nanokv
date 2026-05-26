#include "../../include/redis_wrapper/redis_wrapper.h"
#include "../../include/config/config.h"
#include "../../include/consts.h"
#include "../../include/lsm/level_iterator.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <optional>
#include <shared_mutex>
#include <sstream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tiny_lsm {

// ************************ Redis Helper Func *************************

std::vector<std::string>
get_fileds_from_hash_value(const std::optional<std::string> &field_list_opt) {
  std::vector<std::string> fields;
  if (!field_list_opt.has_value() || field_list_opt.value().empty())
    return fields;
  std::string s = field_list_opt.value();
  size_t pos = 0;
  while ((pos = s.find(REDIS_LIST_SEPARATOR)) != std::string::npos) {
    fields.push_back(s.substr(0, pos));
    s.erase(0, pos + 1);
  }
  if (!s.empty()) fields.push_back(s);
  return fields;
}

std::string
get_hash_value_from_fields(const std::vector<std::string> &fields) {
  std::string result;
  for (size_t i = 0; i < fields.size(); ++i) {
    if (i > 0) result += REDIS_LIST_SEPARATOR;
    result += fields[i];
  }
  return result;
}

// 将 double 分数格式化为定宽 32 字符字符串，保证字典序与数值序一致
static std::string pad_score(double score) {
  std::ostringstream oss;
  oss << std::setw(REDIS_SORTED_SET_SCORE_LEN) << std::setfill('0')
      << std::fixed << std::setprecision(6) << score;
  return oss.str();
}

RedisWrapper::RedisWrapper(const std::string &db_path) {
  this->lsm = std::make_unique<LSM>(db_path);
  this->default_tran_ = lsm->begin_tran(IsolationLevel::READ_UNCOMMITTED);
}

bool RedisWrapper::is_key_expired(const std::string &key) {
  auto expire_key = get_explire_key(key);
  auto val = default_tran_->get(expire_key);
  if (!val.has_value()) return false;
  uint64_t expire_time = std::stoull(val.value());
  return static_cast<uint64_t>(std::time(nullptr)) >= expire_time;
}

// ************************* Redis Command *************************
// 基础操作
std::string RedisWrapper::set(std::vector<std::string> &args) {
  return redis_set(args[1], args[2]);
}
std::string RedisWrapper::get(std::vector<std::string> &args) {
  return redis_get(args[1]);
}
std::string RedisWrapper::del(std::vector<std::string> &args) {
  return redis_del(args);
}
std::string RedisWrapper::incr(std::vector<std::string> &args) {
  return redis_incr(args[1]);
}

std::string RedisWrapper::decr(std::vector<std::string> &args) {
  return redis_decr(args[1]);
}

std::string RedisWrapper::expire(std::vector<std::string> &args) {
  return redis_expire(args[1], args[2]);
}

std::string RedisWrapper::ttl(std::vector<std::string> &args) {
  return redis_ttl(args[1]);
}

// 哈希操作
std::string RedisWrapper::hset(std::vector<std::string> &args) {
  // return redis_hset(args[1], args[2], args[3]);
  if (args.size() < 4 || (args.size() - 1) % 2 != 1) {
    return "-ERR wrong number of arguments for 'hset' command\r\n";
  }

  const std::string &key = args[1];
  std::vector<std::pair<std::string, std::string>> fieldValues;

  // 从第2个参数开始，每两个为一组 field-value
  for (size_t i = 2; i < args.size(); i += 2) {
    if (i + 1 >= args.size())
      break; // 防止越界
    fieldValues.emplace_back(args[i], args[i + 1]);
  }
  return redis_hset_batch(key, fieldValues);
}

std::string RedisWrapper::hget(std::vector<std::string> &args) {
  return redis_hget(args[1], args[2]);
}

std::string RedisWrapper::hdel(std::vector<std::string> &args) {
  return redis_hdel(args[1], args[2]);
}

std::string RedisWrapper::hkeys(std::vector<std::string> &args) {
  return redis_hkeys(args[1]);
}

// 链表操作
std::string RedisWrapper::lpush(std::vector<std::string> &args) {
  std::string last;
  for (size_t i = 2; i < args.size(); ++i) {
    last = redis_lpush(args[1], args[i]);
  }
  return last;
}
std::string RedisWrapper::rpush(std::vector<std::string> &args) {
  std::string last;
  for (size_t i = 2; i < args.size(); ++i) {
    last = redis_rpush(args[1], args[i]);
  }
  return last;
}
std::string RedisWrapper::lpop(std::vector<std::string> &args) {
  return redis_lpop(args[1]);
}
std::string RedisWrapper::rpop(std::vector<std::string> &args) {
  return redis_rpop(args[1]);
}
std::string RedisWrapper::llen(std::vector<std::string> &args) {
  return redis_llen(args[1]);
}
std::string RedisWrapper::lrange(std::vector<std::string> &args) {
  int start = std::stoi(args[2]);
  int end = std::stoi(args[3]);

  return redis_lrange(args[1], start, end);
}

// 有序集合操作
std::string RedisWrapper::zadd(std::vector<std::string> &args) {
  return redis_zadd(args);
}

std::string RedisWrapper::zrem(std::vector<std::string> &args) {
  return redis_zrem(args);
}

std::string RedisWrapper::zrange(std::vector<std::string> &args) {
  return redis_zrange(args);
}

std::string RedisWrapper::zcard(std::vector<std::string> &args) {

  return redis_zcard(args[1]);
}

std::string RedisWrapper::zscore(std::vector<std::string> &args) {
  return redis_zscore(args[1], args[2]);
}
std::string RedisWrapper::zincrby(std::vector<std::string> &args) {
  return redis_zincrby(args[1], args[2], args[3]);
}

std::string RedisWrapper::zrank(std::vector<std::string> &args) {
  return redis_zrank(args[1], args[2]);
}

// 无序集合操作
std::string RedisWrapper::sadd(std::vector<std::string> &args) {
  return redis_sadd(args);
}

std::string RedisWrapper::srem(std::vector<std::string> &args) {
  return redis_srem(args);
}

std::string RedisWrapper::sismember(std::vector<std::string> &args) {
  return redis_sismember(args[1], args[2]);
}

std::string RedisWrapper::scard(std::vector<std::string> &args) {
  return redis_scard(args[1]);
}

std::string RedisWrapper::smembers(std::vector<std::string> &args) {
  return redis_smembers(args[1]);
}

void RedisWrapper::clear() { this->lsm->clear(); }
void RedisWrapper::flushall() { this->lsm->flush(); }

// *********************** Redis ***********************
// 基础操作
std::string RedisWrapper::redis_incr(const std::string &key) {
  int64_t n = 0;
  auto val = default_tran_->get(key);
  if (val.has_value()) n = std::stoll(val.value());
  n++;
  default_tran_->put(key, std::to_string(n));
  return std::to_string(n);
}

std::string RedisWrapper::redis_decr(const std::string &key) {
  int64_t n = 0;
  auto val = default_tran_->get(key);
  if (val.has_value()) n = std::stoll(val.value());
  n--;
  default_tran_->put(key, std::to_string(n));
  return std::to_string(n);
}

std::string RedisWrapper::redis_del(std::vector<std::string> &args) {
  int del_count = 0;
  for (size_t i = 1; i < args.size(); ++i) {
    default_tran_->put(args[i], "");
    default_tran_->put(get_explire_key(args[i]), "");
    ++del_count;
  }
  return ":" + std::to_string(del_count) + "\r\n";
}

std::string RedisWrapper::redis_expire(const std::string &key,
                                       std::string seconds_count) {
  auto expire_key = get_explire_key(key);
  uint64_t expire_time =
      static_cast<uint64_t>(std::time(nullptr)) + std::stoull(seconds_count);
  default_tran_->put(expire_key, std::to_string(expire_time));
  return ":1\r\n";
}

std::string RedisWrapper::redis_set(std::string &key, std::string &value) {
  default_tran_->put(key, value);
  return "+OK\r\n";
}

std::string RedisWrapper::redis_get(std::string &key) {
  if (is_key_expired(key)) return "$-1\r\n";
  auto val = default_tran_->get(key);
  if (!val.has_value()) return "$-1\r\n";
  return "$" + std::to_string(val.value().size()) + "\r\n" + val.value() +
         "\r\n";
}

std::string RedisWrapper::redis_ttl(std::string &key) {
  auto expire_key = get_explire_key(key);
  auto val = default_tran_->get(expire_key);
  if (!val.has_value()) return ":-2\r\n";
  uint64_t expire_time = std::stoull(val.value());
  uint64_t now = static_cast<uint64_t>(std::time(nullptr));
  if (now >= expire_time) return ":-2\r\n";
  return ":" + std::to_string(expire_time - now) + "\r\n";
}

// 哈希操作
std::string RedisWrapper::redis_hset(const std::string &key,
                                     const std::string &field,
                                     const std::string &value) {
  std::unique_lock<std::shared_mutex> wlock(redis_mtx);
  // 如果 key 已过期，清除 TTL 使后续写入可见
  if (is_key_expired(key)) {
    default_tran_->put(get_explire_key(key), "");
  }
  auto field_key = get_hash_filed_key(key, field);
  bool exists = default_tran_->get(field_key).has_value();
  default_tran_->put(field_key, value);

  if (!exists) {
    auto meta_key = REDIS_HASH_VALUE_PREFFIX + key;
    auto meta_opt = default_tran_->get(meta_key);
    std::vector<std::string> fields;
    if (meta_opt.has_value()) {
      fields = get_fileds_from_hash_value(meta_opt);
    }
    fields.push_back(field);
    default_tran_->put(meta_key, get_hash_value_from_fields(fields));
    return ":1\r\n";
  }
  return ":0\r\n";
}

std::string RedisWrapper::redis_hset_batch(
    const std::string &key,
    std::vector<std::pair<std::string, std::string>> &field_value_pairs) {
  int added = 0;
  for (auto &p : field_value_pairs) {
    auto res = redis_hset(key, p.first, p.second);
    if (res == ":1\r\n") ++added;
  }
  return ":" + std::to_string(added) + "\r\n";
}

std::string RedisWrapper::redis_hget(const std::string &key,
                                     const std::string &field) {
  if (is_key_expired(key)) return "$-1\r\n";
  auto field_key = get_hash_filed_key(key, field);
  auto val = default_tran_->get(field_key);
  if (!val.has_value()) return "$-1\r\n";
  return "$" + std::to_string(val.value().size()) + "\r\n" + val.value() +
         "\r\n";
}

std::string RedisWrapper::redis_hdel(const std::string &key,
                                     const std::string &field) {
  std::unique_lock<std::shared_mutex> wlock(redis_mtx);
  auto field_key = get_hash_filed_key(key, field);
  if (!default_tran_->get(field_key).has_value()) return ":0\r\n";

  default_tran_->put(field_key, "");

  auto meta_key = REDIS_HASH_VALUE_PREFFIX + key;
  auto meta_opt = default_tran_->get(meta_key);
  if (meta_opt.has_value()) {
    auto fields = get_fileds_from_hash_value(meta_opt);
    std::vector<std::string> new_fields;
    for (auto &f : fields) {
      if (f != field) new_fields.push_back(f);
    }
    if (new_fields.empty()) {
      default_tran_->put(meta_key, "");
    } else {
      default_tran_->put(meta_key, get_hash_value_from_fields(new_fields));
    }
  }
  return ":1\r\n";
}

std::string RedisWrapper::redis_hkeys(const std::string &key) {
  if (is_key_expired(key)) return "*0\r\n";
  auto meta_key = REDIS_HASH_VALUE_PREFFIX + key;
  auto meta_opt = default_tran_->get(meta_key);
  auto fields = get_fileds_from_hash_value(meta_opt);
  std::string resp = "*" + std::to_string(fields.size()) + "\r\n";
  for (auto &f : fields) {
    resp += "$" + std::to_string(f.size()) + "\r\n" + f + "\r\n";
  }
  return resp;
}

// 链表操作
std::string RedisWrapper::redis_lpush(const std::string &key,
                                      const std::string &value) {
  std::unique_lock<std::shared_mutex> wlock(redis_mtx);
  std::string list_key = REDIS_LIST_PREFIX + key;
  auto existing = default_tran_->get(list_key);
  std::vector<std::string> elems;

  if (existing.has_value() && !existing.value().empty()) {
    // 按分隔符拆分（使用已有的 helper）
    auto parts = get_fileds_from_hash_value(existing);
    elems = std::move(parts);
  }
  elems.insert(elems.begin(), value);
  default_tran_->put(list_key, get_hash_value_from_fields(elems));
  return ":" + std::to_string(elems.size()) + "\r\n";
}

std::string RedisWrapper::redis_rpush(const std::string &key,
                                      const std::string &value) {
  std::unique_lock<std::shared_mutex> wlock(redis_mtx);
  std::string list_key = REDIS_LIST_PREFIX + key;
  auto existing = default_tran_->get(list_key);
  std::vector<std::string> elems;

  if (existing.has_value() && !existing.value().empty()) {
    auto parts = get_fileds_from_hash_value(existing);
    elems = std::move(parts);
  }
  elems.push_back(value);
  default_tran_->put(list_key, get_hash_value_from_fields(elems));
  return ":" + std::to_string(elems.size()) + "\r\n";
}

std::string RedisWrapper::redis_lpop(const std::string &key) {
  std::unique_lock<std::shared_mutex> wlock(redis_mtx);
  std::string list_key = REDIS_LIST_PREFIX + key;
  auto existing = default_tran_->get(list_key);
  if (!existing.has_value() || existing.value().empty()) return "$-1\r\n";

  auto elems = get_fileds_from_hash_value(existing);
  if (elems.empty()) return "$-1\r\n";

  std::string popped = elems.front();
  elems.erase(elems.begin());
  if (elems.empty()) {
    default_tran_->put(list_key, "");
  } else {
    default_tran_->put(list_key, get_hash_value_from_fields(elems));
  }
  return "$" + std::to_string(popped.size()) + "\r\n" + popped + "\r\n";
}

std::string RedisWrapper::redis_rpop(const std::string &key) {
  std::unique_lock<std::shared_mutex> wlock(redis_mtx);
  std::string list_key = REDIS_LIST_PREFIX + key;
  auto existing = default_tran_->get(list_key);
  if (!existing.has_value() || existing.value().empty()) return "$-1\r\n";

  auto elems = get_fileds_from_hash_value(existing);
  if (elems.empty()) return "$-1\r\n";

  std::string popped = elems.back();
  elems.pop_back();
  if (elems.empty()) {
    default_tran_->put(list_key, "");
  } else {
    default_tran_->put(list_key, get_hash_value_from_fields(elems));
  }
  return "$" + std::to_string(popped.size()) + "\r\n" + popped + "\r\n";
}

std::string RedisWrapper::redis_llen(const std::string &key) {
  std::string list_key = REDIS_LIST_PREFIX + key;
  auto existing = default_tran_->get(list_key);
  if (!existing.has_value() || existing.value().empty()) return ":0\r\n";
  auto elems = get_fileds_from_hash_value(existing);
  return ":" + std::to_string(elems.size()) + "\r\n";
}

std::string RedisWrapper::redis_lrange(const std::string &key, int start,
                                       int stop) {
  std::string list_key = REDIS_LIST_PREFIX + key;
  auto existing = default_tran_->get(list_key);
  if (!existing.has_value() || existing.value().empty()) return "*0\r\n";

  auto elems = get_fileds_from_hash_value(existing);
  int sz = static_cast<int>(elems.size());
  if (start < 0) start = std::max(0, sz + start);
  if (stop < 0) stop = sz + stop;
  if (start > stop || start >= sz) return "*0\r\n";
  stop = std::min(stop, sz - 1);

  int count = stop - start + 1;
  std::string resp = "*" + std::to_string(count) + "\r\n";
  for (int i = start; i <= stop; ++i) {
    resp +=
        "$" + std::to_string(elems[i].size()) + "\r\n" + elems[i] + "\r\n";
  }
  return resp;
}

std::string RedisWrapper::redis_zadd(std::vector<std::string> &args) {
  std::unique_lock<std::shared_mutex> wlock(redis_mtx);
  const std::string &key = args[1];
  std::string base = REDIS_SORTED_SET_PREFIX + key + '\0';
  std::string m_prefix = base + 'M' + '\0';
  std::string s_prefix = base + 'S' + '\0';
  int added = 0;

  for (size_t i = 2; i + 1 < args.size(); i += 2) {
    double score = std::stod(args[i]);
    const std::string &member = args[i + 1];
    std::string member_key = m_prefix + member;

    auto old = default_tran_->get(member_key);
    if (old.has_value()) {
      double old_score = std::stod(old.value());
      std::string old_score_key = s_prefix + pad_score(old_score) + '\0' + member;
      default_tran_->put(old_score_key, "");
    } else {
      ++added;
    }

    default_tran_->put(member_key, args[i]);
    std::string score_key = s_prefix + pad_score(score) + '\0' + member;
    default_tran_->put(score_key, "1");
  }
  return ":" + std::to_string(added) + "\r\n";
}

std::string RedisWrapper::redis_zrem(std::vector<std::string> &args) {
  std::unique_lock<std::shared_mutex> wlock(redis_mtx);
  const std::string &key = args[1];
  std::string base = REDIS_SORTED_SET_PREFIX + key + '\0';
  std::string m_prefix = base + 'M' + '\0';
  std::string s_prefix = base + 'S' + '\0';
  int removed = 0;

  for (size_t i = 2; i < args.size(); ++i) {
    std::string member_key = m_prefix + args[i];
    auto score_opt = default_tran_->get(member_key);
    if (score_opt.has_value()) {
      default_tran_->put(member_key, "");
      std::string score_key =
          s_prefix + pad_score(std::stod(score_opt.value())) + '\0' + args[i];
      default_tran_->put(score_key, "");
      ++removed;
    }
  }
  return ":" + std::to_string(removed) + "\r\n";
}

std::string RedisWrapper::redis_zrange(std::vector<std::string> &args) {
  const std::string &key = args[1];
  int start = std::stoi(args[2]);
  int stop = std::stoi(args[3]);
  std::string s_prefix =
      REDIS_SORTED_SET_PREFIX + key + '\0' + 'S' + '\0';


  std::vector<std::string> members;
  for (auto it = lsm->begin(0); it != lsm->end(); ++it) {
    auto kv = *it;
    if (kv.first.substr(0, s_prefix.size()) != s_prefix) continue;
    if (kv.second.empty()) continue;
    std::string member_part = kv.first.substr(s_prefix.size());
    size_t sep = member_part.find('\0');
    if (sep != std::string::npos) {
      members.push_back(member_part.substr(sep + 1));
    }
  }

  int sz = static_cast<int>(members.size());
  if (start < 0) start = std::max(0, sz + start);
  if (stop < 0) stop = sz + stop;
  if (start > stop || start >= sz) return "*0\r\n";
  stop = std::min(stop, sz - 1);

  int count = stop - start + 1;
  std::string resp = "*" + std::to_string(count) + "\r\n";
  for (int i = start; i <= stop; ++i) {
    resp += "$" + std::to_string(members[i].size()) + "\r\n" + members[i] +
            "\r\n";
  }
  return resp;
}

std::string RedisWrapper::redis_zcard(const std::string &key) {
  std::string m_prefix =
      REDIS_SORTED_SET_PREFIX + key + '\0' + 'M' + '\0';
  int count = 0;
  for (auto it = lsm->begin(0); it != lsm->end(); ++it) {
    if (it->first.substr(0, m_prefix.size()) != m_prefix) continue;
    if (it->second.empty()) continue;
    ++count;
  }
  return ":" + std::to_string(count) + "\r\n";
}

std::string RedisWrapper::redis_zscore(const std::string &key,
                                       const std::string &elem) {
  std::string member_key =
      REDIS_SORTED_SET_PREFIX + key + '\0' + 'M' + '\0' + elem;
  auto score_opt = default_tran_->get(member_key);
  if (!score_opt.has_value()) return "$-1\r\n";
  double score = std::stod(score_opt.value());
  std::ostringstream oss;
  if (score == std::floor(score)) {
    oss << static_cast<int64_t>(score);
  } else {
    oss << score;
  }
  std::string score_str = oss.str();
  return "$" + std::to_string(score_str.size()) + "\r\n" + score_str + "\r\n";
}

std::string RedisWrapper::redis_zincrby(const std::string &key,
                                        const std::string &increment,
                                        const std::string &elem) {
  std::unique_lock<std::shared_mutex> wlock(redis_mtx);
  std::string base = REDIS_SORTED_SET_PREFIX + key + '\0';
  std::string m_prefix = base + 'M' + '\0';
  std::string s_prefix = base + 'S' + '\0';
  std::string member_key = m_prefix + elem;

  double new_score = std::stod(increment);
  auto old_opt = default_tran_->get(member_key);
  if (old_opt.has_value()) {
    new_score += std::stod(old_opt.value());
    std::string old_score_key =
        s_prefix + pad_score(std::stod(old_opt.value())) + '\0' + elem;
    default_tran_->put(old_score_key, "");
  }

  default_tran_->put(member_key, std::to_string(new_score));
  std::string new_score_key = s_prefix + pad_score(new_score) + '\0' + elem;
  default_tran_->put(new_score_key, "1");
  return ":" + std::to_string(static_cast<int64_t>(new_score)) + "\r\n";
}

std::string RedisWrapper::redis_zrank(const std::string &key,
                                      const std::string &elem) {
  std::string s_prefix =
      REDIS_SORTED_SET_PREFIX + key + '\0' + 'S' + '\0';
  int rank = 0;
  for (auto it = lsm->begin(0); it != lsm->end(); ++it) {
    auto kv = *it;
    if (kv.second.empty()) continue;
    if (kv.first.substr(0, s_prefix.size()) != s_prefix) continue;
    std::string member_part = kv.first.substr(s_prefix.size());
    size_t sep = member_part.find('\0');
    if (sep != std::string::npos && member_part.substr(sep + 1) == elem) {
      return ":" + std::to_string(rank) + "\r\n";
    }
    ++rank;
  }
  return "$-1\r\n";
}

std::string RedisWrapper::redis_sadd(std::vector<std::string> &args) {
  const std::string &key = args[1];
  std::string prefix = REDIS_SET_PREFIX + key + '\0';
  int added = 0;
  for (size_t i = 2; i < args.size(); ++i) {
    std::string member_key = prefix + args[i];
    if (!default_tran_->get(member_key).has_value()) {
      default_tran_->put(member_key, "1");
      ++added;
    }
  }
  return ":" + std::to_string(added) + "\r\n";
}

std::string RedisWrapper::redis_srem(std::vector<std::string> &args) {
  const std::string &key = args[1];
  std::string prefix = REDIS_SET_PREFIX + key + '\0';
  int removed = 0;
  for (size_t i = 2; i < args.size(); ++i) {
    std::string member_key = prefix + args[i];
    if (default_tran_->get(member_key).has_value()) {
      default_tran_->put(member_key, "");
      ++removed;
    }
  }
  return ":" + std::to_string(removed) + "\r\n";
}

std::string RedisWrapper::redis_sismember(const std::string &key,
                                          const std::string &member) {
  std::string member_key = REDIS_SET_PREFIX + key + '\0' + member;
  if (default_tran_->get(member_key).has_value()) return ":1\r\n";
  return ":0\r\n";
}

std::string RedisWrapper::redis_scard(const std::string &key) {
  std::string prefix = REDIS_SET_PREFIX + key + '\0';
  int count = 0;
  for (auto it = lsm->begin(0); it != lsm->end(); ++it) {
    auto kv = *it;
    if (kv.first.substr(0, prefix.size()) != prefix) continue;
    if (kv.second.empty()) continue;
    ++count;
  }
  return ":" + std::to_string(count) + "\r\n";
}

std::string RedisWrapper::redis_smembers(const std::string &key) {
  std::string prefix = REDIS_SET_PREFIX + key + '\0';
  std::vector<std::string> members;
  for (auto it = lsm->begin(0); it != lsm->end(); ++it) {
    auto kv = *it;
    if (kv.first.substr(0, prefix.size()) != prefix) continue;
    if (kv.second.empty()) continue;
    members.push_back(kv.first.substr(prefix.size()));
  }
  std::string resp = "*" + std::to_string(members.size()) + "\r\n";
  for (auto &m : members) {
    resp += "$" + std::to_string(m.size()) + "\r\n" + m + "\r\n";
  }
  return resp;
}
} // namespace tiny_lsm