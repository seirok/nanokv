#pragma once
#include <bits/stdint-uintn.h>
#include <set>
namespace tiny_lsm {
struct SnapShot {
  uint64_t cur_tranc_id_;
  uint64_t nextToallocTranc_id_;
  std::set<uint64_t> active_trans_ids;

  bool recordIsLegal(const uint64_t tranc_id) {
    if (tranc_id < *active_trans_ids.begin()) {
      return true;
    }
    if (tranc_id >= nextToallocTranc_id_) {
      return false;
    }
    auto it = active_trans_ids.find(tranc_id);
    if (it == active_trans_ids.end()) {
      return true;
    }
    if (*it == cur_tranc_id_) { // 当前record由当前事务所创建
      return true;
    }
    return false;
  };
  void clear() {
    cur_tranc_id_ = 0;
    std::set<uint64_t>{}.swap(active_trans_ids);
  }
};
} // namespace tiny_lsm