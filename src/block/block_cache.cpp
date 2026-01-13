#include "../../include/block/block_cache.h"
#include "../../include/block/block.h"
#include <chrono>
#include <list>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace tiny_lsm {
BlockCache::BlockCache(size_t capacity, size_t k)
    : capacity_(capacity), k_(k) {}

BlockCache::~BlockCache() = default;

std::shared_ptr<Block> BlockCache::get(int sst_id, int block_id) {
  // TODO: Lab 4.8 查询一个 Block
  total_requests_++;
  auto query_pair = std::pair<int, int>(sst_id, block_id);
  auto it = cache_map_.find(query_pair);
  if (it != cache_map_.end()) {
    hit_requests_++;
    auto &cache_item = *it->second;
    cache_item.access_count++;
    if (cache_item.access_count < k_) {
      cache_list_less_k.splice(cache_list_less_k.begin(), cache_list_less_k,
                               it->second);
      return cache_list_less_k.begin()->cache_block;
    } else if (cache_item.access_count > k_) {
      cache_list_greater_k.splice(cache_list_greater_k.begin(),
                                  cache_list_greater_k, it->second);
      cache_item.access_count--;
    } else {
      cache_list_greater_k.splice(cache_list_greater_k.begin(),
                                  cache_list_less_k, it->second);
    }
    return cache_list_greater_k.begin()->cache_block;
  } else {
    return nullptr;
  }
}

void BlockCache::put(int sst_id, int block_id, std::shared_ptr<Block> block) {
  // TODO: Lab 4.8 插入一个 Block
  auto pair = std::pair<int, int>{sst_id, block_id};
  auto it = cache_map_.find(pair);
  if (it != cache_map_.end()) {
    auto &cache_item = *it->second;
    cache_item.cache_block = block;
    cache_item.access_count++;
    if (cache_item.access_count < k_) {
      cache_list_less_k.splice(cache_list_less_k.begin(), cache_list_less_k,
                               it->second);
    } else if (cache_item.access_count > k_) {
      cache_list_greater_k.splice(cache_list_greater_k.begin(),
                                  cache_list_greater_k, it->second);
      cache_item.access_count--;
    } else {
      cache_list_greater_k.splice(cache_list_greater_k.begin(),
                                  cache_list_less_k, it->second);
    }
  } else {
    auto cache_item = std::make_shared<CacheItem>(sst_id, block_id, block,
                                                  1); // 时间戳目前设置为0
    if (cache_map_.size() == capacity_) {
      CacheItem eviction_item;
      if (!cache_list_less_k.empty()) {
        eviction_item = *std::prev(cache_list_less_k.end());
        cache_list_less_k.erase(std::prev(cache_list_less_k.end()));
      } else {
        eviction_item = *std::prev(cache_list_greater_k.end());
        cache_list_greater_k.erase(std::prev(cache_list_greater_k.end()));
      }
      cache_map_.erase(
          std::pair<int, int>{eviction_item.sst_id, eviction_item.block_id});
      cache_list_less_k.push_front(*cache_item);
    } else {
      cache_list_less_k.push_front(*cache_item);
    }
    cache_map_[pair] = cache_list_less_k.begin();
  }
}

double BlockCache::hit_rate() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return total_requests_ == 0
             ? 0.0
             : static_cast<double>(hit_requests_) / total_requests_;
}

void BlockCache::update_access_count(std::list<CacheItem>::iterator it) {
  // TODO: Lab 4.8 更新统计信息
}
} // namespace tiny_lsm