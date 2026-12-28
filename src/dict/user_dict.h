#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include "engine/candidate.h"

struct sqlite3;

namespace yunhan {

// 用户词频：仅保存 (来源, 查询键, 上屏文本) -> 次数，不记录输入上下文。
class UserDict {
 public:
  explicit UserDict(std::filesystem::path db_path = default_db_path());
  ~UserDict();
  UserDict(const UserDict&) = delete;
  UserDict& operator=(const UserDict&) = delete;

  // 打开/创建 user.db 并加载到内存；损坏时改名为 .bak 后以空表运行。
  bool load();
  [[nodiscard]] bool persistent() const { return db_ != nullptr; }
  [[nodiscard]] bool loaded() const { return loaded_; }

  [[nodiscard]] int32_t count(Source source, std::string_view query_key,
                              std::string_view text) const;
  void record(Source source, std::string_view query_key, std::string_view text);
  bool flush();

  [[nodiscard]] bool has_dirty() const { return !dirty_.empty(); }
  [[nodiscard]] std::size_t dirty_count() const { return dirty_.size(); }
  [[nodiscard]] std::size_t size() const { return counts_.size(); }

  [[nodiscard]] const std::filesystem::path& db_path() const { return db_path_; }
  static std::filesystem::path default_db_path();

  static constexpr std::size_t kFlushThreshold = 200;

 private:
  struct Key {
    Source source = Source::Wubi;
    std::string query_key;
    std::string text;

    bool operator==(const Key& other) const = default;
  };

  struct KeyHash {
    std::size_t operator()(const Key& key) const noexcept;
  };

  bool open_and_load(bool allow_backup);

  std::filesystem::path db_path_;
  sqlite3* db_ = nullptr;
  bool loaded_ = false;
  std::unordered_map<Key, int32_t, KeyHash> counts_;
  std::unordered_set<Key, KeyHash> dirty_;
};

}  // namespace yunhan
