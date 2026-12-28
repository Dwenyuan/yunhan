#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>

struct sqlite3;

namespace yunhan {

class CharToWubi {
 public:
  bool load(sqlite3* db, std::string* error);

  // 未收录时返回空字符串。
  [[nodiscard]] std::string lookup(std::string_view text) const;
  [[nodiscard]] std::size_t size() const { return map_.size(); }

 private:
  std::unordered_map<std::string, std::string> map_;
};

}  // namespace yunhan
