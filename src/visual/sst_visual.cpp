#include "../../include/visual/sst_visual.h"
#include <string>

void Visual::read(const std::string &file_path) { // 读取SST文件
  size_t pos = file_path.find_last_of("/");
  std::string file_name = file_path.substr(pos + 1, file_path.size() - pos - 1);
  size_t dot_pos = file_name.find(".");
  std::string id_str = file_name.substr(4, dot_pos - 1 - 4 + 1);
  size_t sst_id = std::stoull(id_str);
  sst_ = tiny_lsm::SST::open(sst_id, tiny_lsm::FileObj::open(file_path, false),
                             nullptr);
}
bool Visual::write(const std::string &output_path) {
  // 检查是否需要创建目录
  fs::path path(output_path);
  fs::path dir = path.parent_path();
  if (!dir.empty() && !fs::exists(dir)) {
    try {
      if (!fs::create_directories(dir)) {
        std::cerr << "无法创建目录: " << dir << std::endl;
        return false;
      }
      std::cout << "已创建目录: " << fs::absolute(dir) << std::endl;
    } catch (const fs::filesystem_error &e) {
      std::cerr << "创建目录失败: " << e.what() << std::endl;
      return false;
    }
  }

  std::ofstream file(output_path, std::ios::out | std::ios::trunc);
  if (!file.is_open()) {
    std::cerr << "无法创建/打开文件: " << output_path << std::endl;
    return false; // 这里缺少了返回false！
  }
  const auto &data = sst_->print_sst();
  for (const auto &line : data) {
    file << line << " ";
  }
  return true;
}

void Visual::clear(const std::string &dir) {
  for (const auto &entry : fs::directory_iterator(dir)) {
    try {
      if (fs::is_directory(entry.path())) {
        fs::remove_all(entry.path()); // 递归删除子目录
      } else {
        fs::remove(entry.path()); // 删除文件
      }
    } catch (const fs::filesystem_error &e) {
      std::cerr << "删除失败: " << entry.path() << " - " << e.what()
                << std::endl;
    }
  }
}
