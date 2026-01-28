#include "../sst/sst.h"
#include "../utils/files.h"
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
namespace fs = std::filesystem;
class SstIterator;
class Visual {
public:
  Visual() = default;
  Visual(const std::string &file_path, const std::string &output_path,
         size_t sst_id)
      : file_path_(file_path), output_path_(output_path), sst_id_(sst_id){};
  // 从指定的绝对路径下读取sst文件
  void read(const std::string &);
  // 将可视化sst数据写入到指定路径下
  bool write(const std::string &);

  void clear(const std::string &);

private:
  std::string file_path_;
  std::string output_path_;
  size_t sst_id_;
  std::shared_ptr<tiny_lsm::SST> sst_;
};