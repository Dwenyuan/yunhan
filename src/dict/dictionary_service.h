#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "dict/char_to_wubi.h"
#include "dict/pinyin_dict.h"
#include "dict/user_dict.h"
#include "dict/wubi_dict.h"
#include "engine/state_machine.h"

namespace yunhan {

class DictionaryService final : public CandidateProvider {
 public:
  explicit DictionaryService(
      std::filesystem::path db_path = default_db_path(),
      std::filesystem::path user_db_path = UserDict::default_db_path());
  ~DictionaryService() override;

  bool ensure_loaded();
  [[nodiscard]] bool loaded() const { return loaded_; }
  [[nodiscard]] const std::filesystem::path& db_path() const { return db_path_; }

  std::vector<Candidate> query_wubi(std::string_view buffer) override;
  std::vector<Candidate> query_pinyin(std::string_view buffer) override;
  std::string wubi_annotation(std::string_view text) override;
  void record_selection(Source source, std::string_view query_key,
                        std::string_view text) override;

  void flush_user_dict();
  [[nodiscard]] bool has_dirty_user_data() const { return user_dict_.has_dirty(); }
  [[nodiscard]] const UserDict& user_dict() const { return user_dict_; }
  [[nodiscard]] UserDict& user_dict() { return user_dict_; }

  static std::filesystem::path default_db_path();

 private:
  std::filesystem::path db_path_;
  bool load_attempted_ = false;
  bool loaded_ = false;
  WubiDict wubi_;
  CharToWubi char_to_wubi_;
  PinyinDict pinyin_;
  UserDict user_dict_;
};

}  // namespace yunhan
