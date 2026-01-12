#include "../../include/lsm/level_iterator.h"
#include "../../include/lsm/engine.h"
#include "../../include/sst/concact_iterator.h"
#include "../../include/sst/sst.h"
#include <memory>
#include <shared_mutex>
#include <string>

// TODO: 需要进行单元测试
namespace tiny_lsm {
Level_Iterator::Level_Iterator(std::shared_ptr<LSMEngine> engine,
                               uint64_t max_tranc_id)
    : engine_(engine), max_tranc_id_(max_tranc_id), rlock_(engine_->ssts_mtx) {
  // 成员变量获取sst读锁

  // 1. 获取内存部分迭代器
  // TODO: 这里最好修改 memtable.begin 使其返回一个指针, 避免多余的内存拷贝
  auto mem_iter = engine_->memtable.begin(max_tranc_id_);
  std::shared_ptr<HeapIterator> mem_iter_ptr = std::make_shared<HeapIterator>();
  *mem_iter_ptr = mem_iter;
  iter_vec.push_back(mem_iter_ptr);

  // 2. 获取 L0 层的迭代器
  std::vector<SearchItem> item_vec;
  for (auto &sst_id : engine_->level_sst_ids[0]) {
    auto sst = engine_->ssts[sst_id];
    for (auto iter = sst->begin(max_tranc_id_);
         iter.is_valid() && iter != sst->end(); ++iter) {
      // 这里越新的sst的idx越大, 我们需要让新的sst优先在堆顶
      // 让新的sst(拥有更大的idx)排序在前面, 反转符号就行了
      if (max_tranc_id_ != 0 && iter.get_tranc_id() > max_tranc_id_) {
        // 如果开启了事务, 比当前事务 id 更大的记录是不可见的
        continue;
      }
      item_vec.emplace_back(iter.key(), iter.value(), -sst_id, 0,
                            iter.get_tranc_id());
    }
  }
  std::shared_ptr<HeapIterator> l0_iter_ptr =
      std::make_shared<HeapIterator>(item_vec, false, max_tranc_id);
  iter_vec.push_back(l0_iter_ptr);

  // 3. 获取其他层的迭代器
  for (auto &[level, sst_id_list] : engine_->level_sst_ids) {
    if (level == 0) {
      continue;
    }
    std::vector<std::shared_ptr<SST>> ssts;
    for (auto sst_id : sst_id_list) {
      auto sst = engine_->ssts[sst_id];
      ssts.push_back(sst);
      std::shared_ptr<ConcactIterator> level_i_iter =
          std::make_shared<ConcactIterator>(ssts, max_tranc_id);
      iter_vec.push_back(level_i_iter);
    }
  }

  while (!is_end()) {
    auto [min_idx, _] = get_min_key_idx();
    cur_idx_ = min_idx;
    update_current();
    auto cached_kv = *cached_value;
    if (cached_kv.second.size() == 0) {
      // 如果当前值为空, 说明当前key已经被删除了
      // 需要跳过这个key
      skip_key(cached_value->first);
      continue;
    } else {
      // 找到一个合法的键值对, 跳出循环
      break;
    }
  }
}

/**
 * @brief 获取当前层级迭代器中的最小键及其索引
 *
 * 该函数遍历层级中的所有有效迭代器，找到具有最小键的迭代器索引。当存在多个相同键时，
 * 根据事务ID进行优先级判断，事务ID较大的迭代器具有更高优先级。
 *
 * @return std::pair<size_t, std::string>
 * 返回一个包含最小键索引和最小键的键值对：
 *         - first: 最小键对应的迭代器在iter_vec中的索引
 *         - second: 最小键的字符串值
 *
 * @note 函数会跳过所有无效的迭代器（is_valid()返回false的迭代器）
 * @note
 * 当多个迭代器具有相同的最小键时，如果max_tranc_id_不为0，则选择事务ID较大的迭代器
 * @note 如果所有迭代器都无效，返回的索引为0，键为空字符串
 *
 * 算法逻辑：
 * 1. 遍历所有迭代器，跳过无效的迭代器
 * 2. 首次遇到有效迭代器时初始化最小键和索引
 * 3. 后续迭代中比较键的大小，更新最小键和索引
 * 4. 遇到相同键时，根据事务ID决定优先级
 */
std::pair<size_t, std::string> Level_Iterator::get_min_key_idx() const {
  size_t min_idx = 0;
  std::string min_key = "";
  for (size_t i = 0; i < iter_vec.size(); ++i) {
    if (!iter_vec[i]->is_valid()) {
      // 如果当前迭代器无效, 则跳过
      continue;
    } else if (min_key == "") {
      // 第一次初始化
      min_key = (**iter_vec[i]).first;
      min_idx = i;
    } else if ((**iter_vec[i]).first < (**iter_vec[min_idx]).first) {
      // 更新最小key和索引
      min_key = (**iter_vec[i]).first;
      min_idx = i;
    } else if ((**iter_vec[i]).first == min_key) {
      // key相同时, 事务id大的排前面
      if (max_tranc_id_ != 0) {
        if ((*iter_vec[i]).get_tranc_id() >
            (*iter_vec[min_idx]).get_tranc_id()) {
          min_idx = i;
        }
      }
    }
  }
  return std::make_pair(min_idx, min_key);
}

void Level_Iterator::skip_key(const std::string &key) {
  for (size_t i = 0; i < iter_vec.size(); ++i) {
    while ((*iter_vec[i]).is_valid() && (**iter_vec[i]).first == key) {
      // 如果找到当前key, 则跳过这个key
      ++(*iter_vec[i]);
    }
  }
}

void Level_Iterator::update_current() const {
  if (!(*iter_vec[cur_idx_]).is_valid()) {
    throw std::runtime_error("Level_Iterator is invalid");
  }
  // Ensure cached_value points to the correct value_type
  auto cur_kv = *(*iter_vec[cur_idx_]);
  cached_value = std::make_optional<value_type>(cur_kv.first, cur_kv.second);
}

/**
 * @brief 前缀递增操作符，移动到下一个有效的键值对
 *
 * 该操作符实现迭代器的前进操作。首先跳过所有与当前键相同的键值对，
 * 然后在剩余的迭代器中寻找具有最小键的迭代器作为新的当前位置。
 * 如果找到的键值对值为空（表示该键已被删除），则继续跳过该键的所有出现。
 *
 * @return BaseIterator& 返回当前迭代器的引用，支持链式操作
 *
 * @note 函数会跳过被标记为删除的键值对（值为空的键值对）
 * @note 如果所有迭代器都已到达末尾，则当前迭代器会标记为结束状态
 *
 * 处理流程：
 * 1. 跳过所有与当前键相同的键值对
 * 2. 循环直到找到有效键值对或到达末尾：
 *    a. 获取当前最小键的迭代器索引
 *    b. 更新当前索引和缓存值
 *    c. 如果值为空（已删除），跳过该键的所有出现继续循环
 *    d. 如果找到有效键值对，跳出循环
 */
BaseIterator &Level_Iterator::operator++() {
  // 先跳过和当前 key 相同的部分
  skip_key(cached_value->first);

  // 重新选择key最小的迭代器
  while (!is_end()) {
    auto [min_idx, _] = get_min_key_idx();
    cur_idx_ = min_idx;
    update_current();
    if (cached_value->second.size() == 0) {
      // 如果当前值为空, 说明当前key已经被删除了
      // 需要跳过这个key
      skip_key(cached_value->first);
      continue;
    } else {
      // 找到一个合法的键值对, 跳出循环
      break;
    }
  }
  return *this;
}

bool Level_Iterator::operator==(const BaseIterator &other) const {
  if (other.get_type() != IteratorType::LevelIterator) {
    return false;
  }
  if (other.is_valid() && is_valid()) {
    return (*other).first == cached_value->first &&
           (*other).second == cached_value->second;
  }
  if (!other.is_valid() && !is_valid()) {
    return true;
  }
  return false;
}

bool Level_Iterator::operator!=(const BaseIterator &other) const {
  return !(*this == other);
}

BaseIterator::value_type Level_Iterator::operator*() const {
  if (!cached_value.has_value()) {
    throw std::runtime_error("Level_Iterator is invalid");
  }
  return *cached_value;
}

IteratorType Level_Iterator::get_type() const {
  return IteratorType::LevelIterator;
}

uint64_t Level_Iterator::get_tranc_id() const { return max_tranc_id_; }

/**
 * @brief 检查层级迭代器是否到达末尾
 *
 * 该函数用于判断当前层级迭代器是否已经遍历完所有有效数据。
 * 当层级中 所有 包含的迭代器都处于无效状态时，认为迭代器已到达末尾。
 *
 * @return bool 返回布尔值表示是否到达末尾：
 *         - true: 所有迭代器都已无效，到达末尾
 *         - false: 至少存在一个有效迭代器，未到达末尾
 *
 * @note 函数会遍历层级中的所有迭代器，只要发现一个有效迭代器就立即返回false
 * @note 该函数不会修改迭代器的状态，是const成员函数
 * @note 对于空的迭代器Level_Iterator{}, 无法进入for循环，直接返回true
 */
bool Level_Iterator::is_end() const {
  for (auto &iter : iter_vec) {
    if ((*iter).is_valid()) {
      return false;
    }
  }
  return true;
}

bool Level_Iterator::is_valid() const { return !is_end(); }

BaseIterator::pointer Level_Iterator::operator->() const {
  update_current();
  return &(*cached_value);
}
} // namespace tiny_lsm