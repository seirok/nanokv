#include "../../include/wal/wal.h"
#include "spdlog/spdlog.h"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <vector>

namespace tiny_lsm {

// 从零开始的初始化流程
WAL::WAL(const std::string &log_dir, size_t buffer_size,
         uint64_t max_finished_tranc_id, uint64_t clean_interval,
         uint64_t file_size_limit)
    : buffer_size_(buffer_size),
      file_size_limit_(file_size_limit),
      max_finished_tranc_id_(max_finished_tranc_id),
      clean_interval_(clean_interval) {
  // 确保日志目录存在
  std::filesystem::create_directories(log_dir);

  active_log_path_ = log_dir + "/wal_active";

  // 如果文件已存在（上次异常退出遗留），以追加模式打开
  bool exists = std::filesystem::exists(active_log_path_);
  log_file_ = FileObj::open(active_log_path_, !exists);

  spdlog::info("WAL initialized at {}, {}",
               active_log_path_, exists ? "appending" : "new file");

  // 启动 cleaner 后台线程
  running_ = true;
  cleaner_thread_ = std::thread(&WAL::cleaner, this);
}

WAL::~WAL() {
  running_ = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    flush_unlocked();
  }
  if (cleaner_thread_.joinable()) {
    cleaner_thread_.join();
  }
  spdlog::info("WAL destroyed");
}

std::map<uint64_t, std::vector<Record>>
WAL::recover(const std::string &log_dir, uint64_t max_flushed_tranc_id) {
  std::map<uint64_t, std::vector<Record>> result;
  std::string active_path = log_dir + "/wal_active";

  if (!std::filesystem::exists(active_path)) {
    return result;
  }

  auto file = FileObj::open(active_path, false);
  size_t file_sz = file.size();
  if (file_sz == 0) {
    return result;
  }

  auto data = file.read_to_slice(0, file_sz);
  auto records = Record::decode(data);

  // 按 tranc_id 分组，同时标记已提交的事务
  std::map<uint64_t, std::vector<Record>> txn_records;
  std::set<uint64_t> committed_txns;
  for (const auto &rec : records) {
    txn_records[rec.getTrancId()].push_back(rec);
    if (rec.getOperationType() == OperationType::COMMIT) {
      committed_txns.insert(rec.getTrancId());
    }
  }

  // 只返回已提交且尚未刷入 SST 的事务
  for (auto txn_id : committed_txns) {
    if (txn_id > max_flushed_tranc_id) {
      result[txn_id] = std::move(txn_records[txn_id]);
      spdlog::info("WAL recover: will replay txn_id={}", txn_id);
    }
  }

  return result;
}

void WAL::log(const std::vector<Record> &records, bool force_flush) {
  std::lock_guard<std::mutex> lock(mutex_);
  for (const auto &r : records) {
    auto encoded = r.encode();
    log_buffer_.insert(log_buffer_.end(), encoded.begin(), encoded.end());
  }
  if (log_buffer_.size() >= buffer_size_ || force_flush) {
    flush_unlocked();
  }
}

void WAL::flush() {
  std::lock_guard<std::mutex> lock(mutex_);
  flush_unlocked();
}

void WAL::flush_unlocked() {
  if (log_buffer_.empty()) {
    return;
  }
  log_file_.append(log_buffer_);
  log_file_.sync();
  log_buffer_.clear();
}

void WAL::cleaner() {
  spdlog::info("WAL cleaner thread started, interval={}s", clean_interval_);
  while (running_) {
    std::this_thread::sleep_for(std::chrono::seconds(clean_interval_));
    if (!running_) break;

    // 简单策略：读取当前 WAL 中最大 tranc_id
    // 若所有记录都已刷盘（max <= max_finished_tranc_id_），则截断 WAL 文件
    std::lock_guard<std::mutex> lock(mutex_);

    size_t file_sz = log_file_.size();
    if (file_sz == 0) {
      continue;
    }

    auto data = log_file_.read_to_slice(0, file_sz);
    auto records = Record::decode(data);

    uint64_t max_tranc_id = 0;
    for (const auto &rec : records) {
      if (rec.getTrancId() > max_tranc_id) {
        max_tranc_id = rec.getTrancId();
      }
    }

    if (max_tranc_id <= max_finished_tranc_id_) {
      spdlog::info("WAL cleaner: truncating WAL (max_tranc_id={} <= "
                   "max_finished_tranc_id_={})",
                   max_tranc_id, max_finished_tranc_id_);
      // 重建空 WAL 文件
      log_file_.del_file();
      log_file_ = FileObj::open(active_log_path_, true);
    }
  }
  spdlog::info("WAL cleaner thread stopped");
}

} // namespace tiny_lsm
