#include "char_to_wubi.h"

#include <sqlite3.h>

namespace yunhan {

bool CharToWubi::load(sqlite3* db, std::string* error) {
  map_.clear();
  sqlite3_stmt* stmt = nullptr;
  const char* sql = "SELECT text, code FROM char_wubi";
  if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    if (error != nullptr) {
      *error = sqlite3_errmsg(db);
    }
    return false;
  }
  while (sqlite3_step(stmt) == SQLITE_ROW) {
    const auto* text = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
    const auto* code = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
    if (text != nullptr && code != nullptr) {
      map_.emplace(text, code);
    }
  }
  sqlite3_finalize(stmt);
  return true;
}

std::string CharToWubi::lookup(std::string_view text) const {
  const auto it = map_.find(std::string(text));
  return it == map_.end() ? std::string() : it->second;
}

}  // namespace yunhan
