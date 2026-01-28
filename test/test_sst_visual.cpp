#include "../include/visual/sst_visual.h"
#include <cstddef>
#include <string>
int main(int argc, char *argv[]) {
  Visual vis{};
  auto output_directory = std::string(argv[2]);
  vis.clear(output_directory);
  for (const auto &entry :
       fs::recursive_directory_iterator(std::string(argv[1]))) {
    std::string filename = entry.path().filename().string();
    if (!filename.starts_with("sst_")) {
      continue;
    }
    if (entry.is_regular_file()) {
      auto file_path = fs::absolute(entry.path()).string();
      vis.read(file_path);
      auto file_name_bef = entry.path().filename().string();
      size_t dot_pos = file_name_bef.find(".");
      std::string file_name = file_name_bef.substr(0, dot_pos);
      vis.write(output_directory + "/" + file_name);
    }
  }
  return 0;
}