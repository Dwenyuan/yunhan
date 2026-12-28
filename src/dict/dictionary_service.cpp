#include "dictionary_service.h"

#include <sqlite3.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "util/log.h"
#include "util/utf8.h"

namespace yunhan {
namespace {

bool check_schema_version(sqlite3* db, std::string* error) {
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db, "SELECT value FROM meta WHERE key = 'schema_version'", -1,
                         &stmt, nullptr) != SQLITE_OK) {
    *error = sqlite3_errmsg(db);
    return false;
  }
  bool ok = false;
  if (sqlite3_step(stmt) == SQLITE_ROW) {
    const auto* value = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
    ok = value != nullptr && std::string_view(value) == "1";
  }
  sqlite3_finalize(stmt);
  if (!ok) {
    *error = "unsupported or missing schema_version in meta";
  }
  return ok;
}

double user_boost(int32_t count) {
  return 1000.0 * std::log2(static_cast<double>(count) + 2.0);
}

}  // namespace

std::filesystem::path DictionaryService::default_db_path() {
  if (const char* env_path = std::getenv("YUNHAN_DICT_PATH");
      env_path != nullptr && *env_path != '\0') {
    return std::filesystem::path(env_path);
  }
  std::filesystem::path data_home;
  if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg != nullptr && *xdg != '\0') {
    data_home = std::filesystem::path(xdg);
  } else if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') {
    data_home = std::filesystem::path(home) / ".local" / "share";
  } else {
    data_home = std::filesystem::path(".");
  }
  return data_home / "yunhan" / "dict" / "yunhan.db";
}

DictionaryService::DictionaryService(std::filesystem::path db_path,
                                     std::filesystem::path user_db_path)
    : db_path_(std::move(db_path)), user_dict_(std::move(user_db_path)) {}

DictionaryService::~DictionaryService() { user_dict_.flush(); }

bool DictionaryService::ensure_loaded() {
  if (loaded_) {
    return true;
  }
  if (load_attempted_) {
    return false;
  }
  load_attempted_ = true;
  user_dict_.load();

  sqlite3* db = nullptr;
  if (sqlite3_open_v2(db_path_.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
    std::fprintf(stderr, "yunhan: failed to open dictionary %s: %s\n", db_path_.c_str(),
                 db != nullptr ? sqlite3_errmsg(db) : "unknown error");
    if (db != nullptr) sqlite3_close(db);
    return false;
  }

  std::string error;
  bool ok = check_schema_version(db, &error);
  if (ok) {
    ok = wubi_.load(db, &error);
  }
  if (ok) {
    ok = char_to_wubi_.load(db, &error);
  }
  if (ok) {
    ok = pinyin_.load(db, &error);
  }
  sqlite3_close(db);
  if (!ok) {
    std::fprintf(stderr, "yunhan: failed to load dictionary %s: %s\n", db_path_.c_str(),
                 error.c_str());
    return false;
  }
  loaded_ = true;
  log_event("dictionary_loaded");
  return true;
}

std::vector<Candidate> DictionaryService::query_wubi(std::string_view buffer) {
  std::vector<Candidate> candidates;
  if (!ensure_loaded()) {
    return candidates;
  }
  auto score_fn = [this](const WubiEntry& entry) {
    const int32_t user = user_dict_.count(Source::Wubi, entry.code, entry.text);
    return user_boost(user) + static_cast<double>(entry.weight);
  };
  const auto matches = wubi_.query(buffer, score_fn);
  candidates.reserve(matches.size());
  for (const WubiEntry* entry : matches) {
    const int32_t user = user_dict_.count(Source::Wubi, entry->code, entry->text);
    Candidate candidate;
    candidate.commit_text = entry->text;
    candidate.display_text = entry->text;
    candidate.query_key = entry->code;
    candidate.source = Source::Wubi;
    candidate.score = user_boost(user) + static_cast<double>(entry->weight);
    candidates.push_back(std::move(candidate));
  }
  return candidates;
}

std::vector<Candidate> DictionaryService::query_pinyin(std::string_view buffer) {
  if (!ensure_loaded()) {
    return {};
  }
  auto score_fn = [this](const PinyinEntry& entry) {
    const int32_t user = user_dict_.count(Source::Pinyin, entry.pinyin, entry.text);
    return user_boost(user) + static_cast<double>(entry.weight) +
           200.0 * static_cast<double>(count_pinyin_syllables(entry.pinyin) - 1);
  };
  return pinyin_.query(buffer, score_fn);
}

std::string DictionaryService::wubi_annotation(std::string_view text) {
  if (text.empty() || !ensure_loaded()) {
    return "";
  }
  if (utf8_length(text) == 1) {
    std::string code = char_to_wubi_.lookup(text);
    if (!code.empty()) {
      return code;
    }
    return wubi_.annotation_code(text);
  }
  std::string whole = wubi_.annotation_code(text);
  if (!whole.empty()) {
    return whole;
  }
  std::string result;
  for (std::string_view ch : utf8_split(text)) {
    std::string code = char_to_wubi_.lookup(ch);
    if (code.empty()) {
      return "";
    }
    if (!result.empty()) {
      result.push_back(' ');
    }
    result += code;
  }
  return result;
}

void DictionaryService::record_selection(Source source, std::string_view query_key,
                                         std::string_view text) {
  user_dict_.record(source, query_key, text);
}

void DictionaryService::flush_user_dict() { user_dict_.flush(); }

}  // namespace yunhan
