#include "../../include/lsm/engine.h"
#include "../../include/lsm/transaction.h"
#include "../../include/utils/files.h"
#include "spdlog/spdlog.h"
#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <vector>

namespace tiny_lsm {

inline std::string isolation_level_to_string(const IsolationLevel &level) {
  switch (level) {
  case IsolationLevel::READ_UNCOMMITTED:
    return "READ_UNCOMMITTED";
  case IsolationLevel::READ_COMMITTED:
    return "READ_COMMITTED";
  case IsolationLevel::REPEATABLE_READ:
    return "REPEATABLE_READ";
  case IsolationLevel::SERIALIZABLE:
    return "SERIALIZABLE";
  default:
    return "UNKNOWN";
  }
}

// *********************** TranContext ***********************
TranContext::TranContext(uint64_t tranc_id, std::shared_ptr<LSMEngine> engine,
                         std::shared_ptr<TranManager> tranManager,
                         const enum IsolationLevel &isolation_level) {
  // TODO: Lab 5.2 构造函数初始化
}

void TranContext::put(const std::string &key, const std::string &value) {
  // TODO: Lab 5.2 put 实现
  if (isolation_level_ == IsolationLevel::READ_UNCOMMITTED) {
    engine_->put(key, value, tranc_id_);
  } else if (isolation_level_ == IsolationLevel::READ_COMMITTED) {
    temp_map_[key] = value;
  } else if (isolation_level_ == IsolationLevel::REPEATABLE_READ) {
    temp_map_[key] = value;
  } else if (isolation_level_ == IsolationLevel::SERIALIZABLE) {
    temp_map_[key] = value;
  } else {
    throw std::runtime_error("TranContext::put--ILLEGAL ISOLATION LEVEL");
  }
}

void TranContext::remove(const std::string &key) {
  // TODO: Lab 5.2 remove 实现
}

std::optional<std::string> TranContext::get(const std::string &key) {
  // TODO: Lab 5.2 get 实现
  if (isolation_level_ == IsolationLevel::READ_UNCOMMITTED) {
    engine_->get(key, tranc_id_);
  } else if (isolation_level_ == IsolationLevel::READ_COMMITTED) {
    // 先在自身事务上下文中查询
    if (temp_map_.find(key) != temp_map_.end()) {
      return temp_map_[key];
    }
    auto query_res = engine_->get(key, tranc_id_);
    if (query_res.has_value()) {
      return query_res.value().first;
    }
    return std::nullopt;

  } else if (isolation_level_ == IsolationLevel::REPEATABLE_READ) {
    if (read_map_.find(key) != read_map_.end()) {
      auto read_res = read_map_[key];
      if (read_res.has_value()) {
        return read_res.value().first;
      } else {
        return std::nullopt;
      }
    } else {
      auto query_res = engine_->get(key, tranc_id_);
      if (query_res.has_value()) {
        read_map_[key] = query_res.value();
        return query_res.value().first;
      }
      return std::nullopt;
    }
  } else if (isolation_level_ == IsolationLevel::SERIALIZABLE) {
  } else {
    throw std::runtime_error("TranContext::get--ILLEGAL ISOLATION LEVEL");
  }
  return {};
}

bool TranContext::commit(bool test_fail) {
  // TODO: Lab 5.2 commit 实现
  for (auto pair : temp_map_) {
    engine_->put(pair.first, pair.second, tranc_id_);
  }
  return true;
}

bool TranContext::abort() {
  // TODO: Lab 5.2 abort 实现
  return true;
}

enum IsolationLevel TranContext::get_isolation_level() {
  return isolation_level_;
}

// *********************** TranManager ***********************
TranManager::TranManager(std::string data_dir) : data_dir_(data_dir) {
  auto file_path = get_tranc_id_file_path();
  // TODO: Lab 5.2 初始化时读取持久化的事务状态信息
  if (!std::filesystem::exists(file_path)) {
    tranc_id_file_ = FileObj::open(file_path, true);
    flushedTrancIds_.insert(0);
  } else {
    tranc_id_file_ = FileObj::open(file_path, false);
    read_tranc_id_file();
  }
}

void TranManager::init_new_wal() {
  // TODO: Lab 5.x 初始化 wal
}

void TranManager::set_engine(std::shared_ptr<LSMEngine> engine) {
  engine_ = std::move(engine);
}

TranManager::~TranManager() { write_tranc_id_file(); }

void TranManager::write_tranc_id_file() {
  // TODO: Lab 5.2 持久化事务状态信息
  // 共4个8字节的整型id记录
  // std::atomic<uint64_t> nextTransactionId_;
  // std::atomic<uint64_t> max_flushed_tranc_id_;
  // std::atomic<uint64_t> checkpoint_tranc_id_;

  int buffer_size = sizeof(uint64_t) * (flushedTrancIds_.size() + 2);
  std::vector<uint8_t> buf(buffer_size, 0);
  uint64_t nextTransactionId = nextTransactionId_.load();
  uint64_t tranc_size = flushedTrancIds_.size();
  memcpy(buf.data(), &nextTransactionId, sizeof(uint64_t));
  memcpy(buf.data() + sizeof(uint64_t), &tranc_size, sizeof(uint64_t));
  int offset = sizeof(uint64_t) * 2;
  for (auto &tranc_id : flushedTrancIds_) {
    memcpy(buf.data() + offset, &tranc_id, sizeof(uint64_t));
    offset += sizeof(uint64_t);
  }

  tranc_id_file_.write(0, buf);
  tranc_id_file_.sync();
}

void TranManager::read_tranc_id_file() {
  // TODO: Lab 5.2 读取持久化的事务状态信息
  nextTransactionId_ = tranc_id_file_.read_uint64(0);
  uint64_t size = tranc_id_file_.read_uint64(sizeof(uint64_t));
  int offset = sizeof(uint64_t) * 2;
  for (int i = 0; i < size; i++) {
    uint64_t flushed_id = tranc_id_file_.read_uint64(offset);
    flushedTrancIds_.insert(flushed_id);
    offset += sizeof(uint64_t);
  }
}

void TranManager::update_max_finished_tranc_id(uint64_t tranc_id) {
  // TODO: Lab 5.2 更新持久化的事务状态信息
}

void TranManager::update_max_flushed_tranc_id(uint64_t tranc_id) {
  // TODO: Lab 5.2 更新持久化的事务状态信息
}

uint64_t TranManager::getNextTransactionId() {
  return nextTransactionId_.fetch_add(1, std::memory_order_relaxed);
}

uint64_t TranManager::get_max_flushed_tranc_id() {
  return max_flushed_tranc_id_.load();
}

uint64_t TranManager::get_max_finished_tranc_id_() {
  return max_finished_tranc_id_.load();
}

std::shared_ptr<TranContext>
TranManager::new_tranc(const IsolationLevel &isolation_level) {
  // TODO: Lab 5.2 事务上下文分配
  return nullptr;
}
std::string TranManager::get_tranc_id_file_path() {
  if (data_dir_.empty()) {
    data_dir_ = "./";
  }
  return data_dir_ + "/tranc_id";
}

std::map<uint64_t, std::vector<Record>> TranManager::check_recover() {
  // TODO: Lab 5.5
  return {};
}

bool TranManager::write_to_wal(const std::vector<Record> &records) {
  // TODO: Lab 5.4

  return true;
}

// void TranManager::flusher() {
//   while (flush_thread_running_.load()) {
//     std::this_thread::sleep_for(std::chrono::seconds(1));
//     write_tranc_id_file();
//   }
// }
} // namespace tiny_lsm