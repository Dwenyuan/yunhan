#include "user_dict.h"

#include <sqlite3.h>

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <system_error>
#include <utility>

namespace yunhan {
namespace {

const char* kind_for(Source source) {
  return source == Source::Wubi ? "wubi" : "pinyin";
}

bool kind_to_source(const std::string& kind, Source& out) {
  if (kind == "wubi") {
    out = Source::Wubi;
    return true;
  }
  if (kind == "pinyin") {
    out = Source::Pinyin;
    return true;
  }
  return false;
}

bool exec_sql(sqlite3* db, const char* sql) {
  return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

constexpr const char* kSchemaSql = R"SQL(
CREATE TABLE IF NOT EXISTS user_freq (
  kind       TEXT NOT NULL,
  ctx        TEXT NOT NULL,
  text       TEXT NOT NULL,
  count      INTEGER NOT NULL DEFAULT 0,
  updated_at INTEGER NOT NULL,
  PRIMARY KEY (kind, ctx, text)
) WITHOUT ROWID;
)SQL";

}  // namespace

std::size_t UserDict::KeyHash::operator()(const Key& key) const noexcept {
  std::size_t h = std::hash<int>{}(static_cast<int>(key.source));
  auto mix = [&h](const std::string& value) {
    h ^= std::hash<std::string>{}(value) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
  };
  mix(key.query_key);
  mix(key.text);
  return h;
}

std::filesystem::path UserDict::default_db_path() {
  if (const char* env_path = std::getenv("YUNHAN_USER_DB_PATH");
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
  return data_home / "yunhan" / "user.db";
}

UserDict::UserDict(std::filesystem::path db_path) : db_path_(std::move(db_path)) {}

UserDict::~UserDict() {
  if (db_ != nullptr) {
    flush();
    sqlite3_close(db_);
    db_ = nullptr;
  }
}

bool UserDict::open_and_load(bool allow_backup) {
  if (db_ != nullptr) {
    sqlite3_close(db_);
    db_ = nullptr;
  }
  if (!db_path_.parent_path().empty()) {
    std::error_code ec;
    std::filesystem::create_directories(db_path_.parent_path(), ec);
  }

  sqlite3* candidate = nullptr;
  if (sqlite3_open_v2(db_path_.c_str(), &candidate,
                      SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
    if (candidate != nullptr) sqlite3_close(candidate);
    return false;
  }
  sqlite3_busy_timeout(candidate, 1000);
  if (!exec_sql(candidate, "PRAGMA synchronous = NORMAL;") ||
      !exec_sql(candidate, kSchemaSql)) {
    sqlite3_close(candidate);
    if (!allow_backup) return false;
    // 损坏：备份后重建空库
    std::error_code ec;
    const std::filesystem::path backup = db_path_.string() + ".bak";
    std::filesystem::remove(backup, ec);
    ec.clear();
    std::filesystem::rename(db_path_, backup, ec);
    if (ec) {
      return false;
    }
    return open_and_load(false);
  }

  counts_.clear();
  dirty_.clear();
  sqlite3_stmt* stmt = nullptr;
  const char* sql = "SELECT kind, ctx, text, count FROM user_freq";
  if (sqlite3_prepare_v2(candidate, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    sqlite3_close(candidate);
    if (!allow_backup) return false;
    std::error_code ec;
    const std::filesystem::path backup = db_path_.string() + ".bak";
    std::filesystem::remove(backup, ec);
    ec.clear();
    std::filesystem::rename(db_path_, backup, ec);
    if (ec) return false;
    return open_and_load(false);
  }
  while (sqlite3_step(stmt) == SQLITE_ROW) {
    const auto* kind_raw = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
    const auto* ctx_raw = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
    const auto* text_raw = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
    if (kind_raw == nullptr || ctx_raw == nullptr || text_raw == nullptr) continue;
    Source source;
    if (!kind_to_source(kind_raw, source)) continue;
    Key key{source, ctx_raw, text_raw};
    counts_[key] = sqlite3_column_int(stmt, 3);
  }
  sqlite3_finalize(stmt);
  db_ = candidate;
  return true;
}

bool UserDict::load() {
  if (loaded_) {
    return db_ != nullptr;
  }
  loaded_ = true;
  if (!open_and_load(true)) {
    db_ = nullptr;
    counts_.clear();
    dirty_.clear();
    return false;
  }
  return true;
}

int32_t UserDict::count(Source source, std::string_view query_key,
                        std::string_view text) const {
  const auto it = counts_.find(Key{source, std::string(query_key), std::string(text)});
  return it == counts_.end() ? 0 : it->second;
}

void UserDict::record(Source source, std::string_view query_key, std::string_view text) {
  if (!loaded_) {
    load();
  }
  Key key{source, std::string(query_key), std::string(text)};
  int32_t& value = counts_[key];
  ++value;
  dirty_.insert(std::move(key));
  if (dirty_.size() >= kFlushThreshold) {
    flush();
  }
}

bool UserDict::flush() {
  if (dirty_.empty()) {
    return true;
  }
  if (db_ == nullptr) {
    return false;
  }
  if (!exec_sql(db_, "BEGIN IMMEDIATE")) {
    return false;
  }
  sqlite3_stmt* stmt = nullptr;
  const char* sql =
      "INSERT INTO user_freq(kind, ctx, text, count, updated_at) VALUES (?, ?, ?, ?, ?) "
      "ON CONFLICT(kind, ctx, text) DO UPDATE SET "
      "count = excluded.count, updated_at = excluded.updated_at";
  if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    exec_sql(db_, "ROLLBACK");
    return false;
  }
  const sqlite3_int64 now = static_cast<sqlite3_int64>(std::time(nullptr));
  bool ok = true;
  for (const auto& key : dirty_) {
    const auto it = counts_.find(key);
    if (it == counts_.end()) continue;
    sqlite3_reset(stmt);
    sqlite3_clear_bindings(stmt);
    sqlite3_bind_text(stmt, 1, kind_for(key.source), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, key.query_key.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, key.text.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 4, it->second);
    sqlite3_bind_int64(stmt, 5, now);
    if (sqlite3_step(stmt) != SQLITE_DONE) {
      ok = false;
      break;
    }
  }
  sqlite3_finalize(stmt);
  if (!ok) {
    exec_sql(db_, "ROLLBACK");
    return false;
  }
  if (!exec_sql(db_, "COMMIT")) {
    return false;
  }
  dirty_.clear();
  return true;
}

}  // namespace yunhan
