#include "../../include/lsm/engine.h"
#include "../../include/lsm/transaction.h"
#include "../../include/utils/files.h"
#include "basic.h"
#include "spdlog/spdlog.h"
#include <algorithm>
#include <bits/stdint-uintn.h>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <sys/types.h>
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
                         const enum IsolationLevel &isolation_level)
    : tranc_id_(tranc_id), engine_(engine), tranManager_(tranManager),
      isolation_level_(isolation_level) {
  // TODO: Lab 5.2 构造函数初始化
  if (isolation_level ==
      IsolationLevel::REPEATABLE_READ) { // 事务开始时生成视图
    updateSnapshot();
  }
}

void TranContext::put(const std::string &key, const std::string &value) {
  // TODO: Lab 5.2 put 实现
  if (isolation_level_ == IsolationLevel::READ_UNCOMMITTED ||
      isolation_level_ == IsolationLevel::READ_COMMITTED) {
    auto record = Record::putRecord(tranc_id_, key, value);
    tranManager_->write_to_wal({record});        // 先写 WAL
    engine_->put(key, value, tranc_id_);         // 再写入引擎
  } else if (isolation_level_ == IsolationLevel::REPEATABLE_READ) {
    temp_map_[key] = value;
  } else if (isolation_level_ == IsolationLevel::SERIALIZABLE) {
    temp_map_[key] = value;
  } else {
    throw std::runtime_error("TranContext::put: ILLEGAL ISOLATION LEVEL");
  }
}

void TranContext::remove(const std::string &key) {
  auto record = Record::deleteRecord(tranc_id_, key);
  if (isolation_level_ == IsolationLevel::READ_UNCOMMITTED ||
      isolation_level_ == IsolationLevel::READ_COMMITTED) {
    tranManager_->write_to_wal({record});   // 先写 WAL
    engine_->remove(key, tranc_id_);        // 再写入引擎
  } else if (isolation_level_ == IsolationLevel::REPEATABLE_READ) {
    temp_map_[key] = "";  // tombstone
  }
}

std::optional<std::string> TranContext::get(const std::string &key) {
  // TODO: Lab 5.2 get 实现
  std::optional<std::pair<std::string, uint64_t>> res;
  if (isolation_level_ ==
      IsolationLevel::READ_UNCOMMITTED) { // 该级别下查询无需视图
    res = engine_->get(key, nullptr);
  } else if (isolation_level_ == IsolationLevel::READ_COMMITTED) {
    updateSnapshot();
    res = engine_->get(key, std::make_shared<SnapShot>(read_view_));
  } else if (isolation_level_ == IsolationLevel::REPEATABLE_READ) {
    auto it = temp_map_.find(key);
    if (it != temp_map_.end()) {
      res = std::optional<std::pair<std::string, uint64_t>>{
          {it->second, tranc_id_}};
    } else {
      res = engine_->get(key, std::make_shared<SnapShot>(read_view_));
    }

  } else if (isolation_level_ == IsolationLevel::SERIALIZABLE) {
  } else {
    throw std::runtime_error("TranContext::get--ILLEGAL ISOLATION LEVEL");
  }
  if (res.has_value()) {
    if (isolation_level_ == IsolationLevel::REPEATABLE_READ) {
      read_history[res.value().first] = res.value().second;
    }
    return res.value().first;
  } else {
    return std::nullopt;
  }
}

bool TranContext::commit(bool test_fail) {
  // TODO: Lab 5.2 commit 实现
  // TODO: 这里锁的粒度比较大，后续可以考虑减小
  std::lock_guard<std::mutex> lock(tranManager_->get_commit_mutex());
  if (isolation_level_ == IsolationLevel::REPEATABLE_READ) {
    for (const auto &write_item : temp_map_) {
      auto res = engine_->get(write_item.first,
                              std::make_shared<SnapShot>(read_view_));
      if (res.has_value() &&
          res.value().second == read_history[res.value().first]) {
        continue;
      } else {
        abort(); // 事务回滚
        return false;
      }
    }
    // 先写 WAL（包含所有操作 + COMMIT 记录），再写入引擎
    std::vector<Record> wal_records;
    for (const auto &write_item : temp_map_) {
      if (write_item.second.empty()) {
        wal_records.push_back(
            Record::deleteRecord(tranc_id_, write_item.first));
      } else {
        wal_records.push_back(
            Record::putRecord(tranc_id_, write_item.first, write_item.second));
      }
    }
    wal_records.push_back(Record::commitRecord(tranc_id_));
    tranManager_->write_to_wal(wal_records);  // force_flush = true

    for (const auto &write_item : temp_map_) {
      engine_->put(write_item.first, write_item.second, tranc_id_);
    }
  }
  tranManager_->erase_active_tran_id(tranc_id_);
  return true;
}

bool TranContext::abort() {
  // TODO: Lab 5.2 abort 实现
  tranManager_->write_to_wal({Record::rollbackRecord(tranc_id_)});
  tranManager_->erase_active_tran_id(tranc_id_);
  return true;
}

enum IsolationLevel TranContext::get_isolation_level() {
  return isolation_level_;
}

void TranContext::updateSnapshot() {
  read_view_.clear(); // 清空原有视图

  for (const auto &item : tranManager_->activeTrans_) {
    read_view_.active_trans_ids.insert(item.first);
    read_view_.cur_tranc_id_ = tranc_id_;
    read_view_.nextToallocTranc_id_ = tranManager_->getNextTransactionId(false);
  }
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
  std::string wal_dir = data_dir_ + "/wal";
  wal = std::make_shared<WAL>(
      wal_dir,
      4096,                           // buffer_size = 4KB
      max_finished_tranc_id_.load(),  // max_finished_tranc_id
      10,                             // clean_interval = 10s
      64 * 1024 * 1024               // file_size_limit = 64MB
  );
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
  uint64_t current = max_finished_tranc_id_.load();
  while (tranc_id > current) {
    if (max_finished_tranc_id_.compare_exchange_weak(current, tranc_id)) {
      break;
    }
  }
}

void TranManager::update_max_flushed_tranc_id(uint64_t tranc_id) {
  uint64_t current = max_flushed_tranc_id_.load();
  while (tranc_id > current) {
    if (max_flushed_tranc_id_.compare_exchange_weak(current, tranc_id)) {
      break;
    }
  }
}

void TranManager::update_active_trans(
    uint64_t tranc_id, std::shared_ptr<TranContext> tranc_context) {
  activeTrans_[tranc_id] = tranc_context;
}

void TranManager::erase_active_tran_id(uint64_t committed_tranc_id) {
  activeTrans_.erase(committed_tranc_id);
  update_max_finished_tranc_id(committed_tranc_id);
}
uint64_t TranManager::getNextTransactionId(bool currency) {
  if (currency)
    return nextTransactionId_.fetch_add(1, std::memory_order_relaxed);
  return nextTransactionId_;
}

uint64_t TranManager::get_max_flushed_tranc_id() {
  return max_flushed_tranc_id_.load();
}

uint64_t TranManager::get_max_finished_tranc_id_() {
  return max_finished_tranc_id_.load();
}

std::shared_ptr<TranContext> TranManager::get_trancContext(uint64_t tranc_id) {
  auto it = activeTrans_.find(tranc_id);
  if (it == activeTrans_.end()) {
    throw std::runtime_error("TranManager::get_trancContext: invalid tranc id");
  }
  return it->second;
}

std::mutex &TranManager::get_commit_mutex() { return commit_mutex; }

std::shared_ptr<TranContext>
TranManager::new_tranc(const IsolationLevel &isolation_level) {
  // TODO: Lab 5.2 事务上下文分配
  auto new_tranc_id = getNextTransactionId(true);

  if (activeTrans_.find(new_tranc_id) != activeTrans_.end()) {
    throw std::runtime_error(
        "TranManager::new_tranc: Transaction already exists");
  }
  activeTrans_[new_tranc_id] = nullptr;
  activeTrans_[new_tranc_id] = std::make_shared<TranContext>(
      new_tranc_id, engine_, shared_from_this(), isolation_level);

  write_to_wal({Record::createRecord(new_tranc_id)});

  return activeTrans_[new_tranc_id];
}
std::string TranManager::get_tranc_id_file_path() {
  if (data_dir_.empty()) {
    data_dir_ = "./";
  }
  return data_dir_ + "/tranc_id";
}

std::map<uint64_t, std::vector<Record>> TranManager::check_recover() {
  if (!wal) return {};

  std::string wal_dir = data_dir_ + "/wal";
  auto recovered = WAL::recover(wal_dir, max_flushed_tranc_id_.load());

  // 重放 recovered records 到 engine
  for (auto &[tranc_id, records] : recovered) {
    for (auto &record : records) {
      if (record.getOperationType() == OperationType::PUT) {
        engine_->put(record.getKey(), record.getValue(), tranc_id);
      } else if (record.getOperationType() == OperationType::DELETE) {
        engine_->remove(record.getKey(), tranc_id);
      }
    }
    update_max_flushed_tranc_id(tranc_id);
    update_max_finished_tranc_id(tranc_id);
  }

  return recovered;
}

bool TranManager::write_to_wal(const std::vector<Record> &records) {
  if (!wal) return false;

  // commit/rollback 需要立即刷盘
  bool force = false;
  for (const auto &r : records) {
    if (r.getOperationType() == OperationType::COMMIT ||
        r.getOperationType() == OperationType::ROLLBACK) {
      force = true;
      break;
    }
  }
  wal->log(records, force);
  return true;
}

// void TranManager::flusher() {
//   while (flush_thread_running_.load()) {
//     std::this_thread::sleep_for(std::chrono::seconds(1));
//     write_tranc_id_file();
//   }
// }
} // namespace tiny_lsm