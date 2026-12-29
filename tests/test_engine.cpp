#include <ibus.h>
#include <sqlite3.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "ibus/engine.h"
#include "test_framework.h"

namespace {

bool exec_sql(sqlite3* db, const char* sql) {
  return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

std::filesystem::path build_engine_db() {
  const auto path = std::filesystem::temp_directory_path() / "yunhan_test_engine_dict.db";
  std::filesystem::remove(path);
  sqlite3* db = nullptr;
  if (sqlite3_open(path.c_str(), &db) != SQLITE_OK) return {};
  const char* schema = R"SQL(
    CREATE TABLE meta (key TEXT PRIMARY KEY, value TEXT NOT NULL) WITHOUT ROWID;
    INSERT INTO meta VALUES ('schema_version', '2');
    CREATE TABLE wubi_entries (
      code TEXT NOT NULL, text TEXT NOT NULL, weight INTEGER NOT NULL DEFAULT 0,
      freq INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (code, text)) WITHOUT ROWID;
    CREATE INDEX idx_wubi_code ON wubi_entries(code);
    CREATE TABLE char_wubi (text TEXT NOT NULL, code TEXT NOT NULL, PRIMARY KEY (text)) WITHOUT ROWID;
    CREATE TABLE pinyin_syllables (syllable TEXT PRIMARY KEY) WITHOUT ROWID;
    CREATE TABLE pinyin_entries (
      pinyin TEXT NOT NULL, text TEXT NOT NULL, weight INTEGER NOT NULL DEFAULT 0,
      PRIMARY KEY (pinyin, text)) WITHOUT ROWID;
    INSERT INTO wubi_entries(code, text, weight, freq) VALUES ('wqiy', '你', 100, 1000);
    INSERT INTO wubi_entries(code, text, weight, freq) VALUES ('wq', '你', 10, 1000);
    INSERT INTO char_wubi VALUES ('你', 'wqiy');
    INSERT INTO pinyin_syllables VALUES ('ni');
    INSERT INTO pinyin_entries VALUES ('ni', '你', 1000);
  )SQL";
  const bool ok = exec_sql(db, schema);
  sqlite3_close(db);
  return ok ? path : std::filesystem::path{};
}

GLogWriterOutput quiet_log_writer(GLogLevelFlags level, const GLogField* fields,
                                  gsize n_fields, gpointer user_data) {
  if ((level & (G_LOG_LEVEL_CRITICAL | G_LOG_LEVEL_WARNING)) != 0) {
    return G_LOG_WRITER_HANDLED;
  }
  return g_log_writer_default(level, fields, n_fields, user_data);
}

}  // namespace

int main() {
  g_log_set_writer_func(quiet_log_writer, nullptr, nullptr);
  const auto dict_path = build_engine_db();
  YH_EXPECT_TRUE(!dict_path.empty());
  const auto user_path = std::filesystem::temp_directory_path() / "yunhan_test_engine_user.db";
  std::filesystem::remove(user_path);
  std::filesystem::remove(user_path.string() + ".bak");
  setenv("YUNHAN_DICT_PATH", dict_path.c_str(), 1);
  setenv("YUNHAN_USER_DB_PATH", user_path.c_str(), 1);

  ibus_init();
  auto* engine = reinterpret_cast<YunhanEngine*>(g_object_new(YUNHAN_TYPE_ENGINE, nullptr));
  IBusEngine* base = IBUS_ENGINE(engine);
  IBusEngineClass* klass = IBUS_ENGINE_GET_CLASS(engine);

  klass->enable(base);

  // 五笔输入并空格上屏（触发用户词频记录与防抖刷盘计时器）
  YH_EXPECT_TRUE(klass->process_key_event(base, 'w', 25, 0));
  YH_EXPECT_TRUE(klass->process_key_event(base, 'q', 24, 0));
  YH_EXPECT_TRUE(klass->process_key_event(base, 'i', 31, 0));
  YH_EXPECT_TRUE(klass->process_key_event(base, 'y', 29, 0));
  YH_EXPECT_TRUE(klass->process_key_event(base, IBUS_KEY_space, 65, 0));
  // 非 Shift 释放事件返回给应用
  YH_EXPECT_TRUE(!klass->process_key_event(base, 'w', 25, IBUS_RELEASE_MASK));

  // Shift_L 单击切换英文，再切回中文
  klass->process_key_event(base, IBUS_KEY_Shift_L, 50, 0);
  klass->process_key_event(base, IBUS_KEY_Shift_L, 50, IBUS_RELEASE_MASK);
  YH_EXPECT_TRUE(!klass->process_key_event(base, 'a', 38, 0));
  klass->process_key_event(base, IBUS_KEY_Shift_L, 50, 0);
  klass->process_key_event(base, IBUS_KEY_Shift_L, 50, IBUS_RELEASE_MASK);

  // 属性菜单：InputMode / ShowWubiCode / 未知属性 / 空属性名
  klass->property_activate(base, "InputMode", 0);
  YH_EXPECT_TRUE(!klass->process_key_event(base, 'b', 56, 0));
  klass->property_activate(base, "InputMode", 0);
  klass->property_activate(base, "ShowWubiCode", 0);
  klass->property_activate(base, "Unknown", 0);
  klass->property_activate(base, nullptr, 0);

  // focus-out 立即刷盘并取消防抖计时器
  klass->focus_in(base);
  klass->focus_out(base);

  klass->reset(base);
  klass->disable(base);
  g_object_unref(engine);

  sqlite3* udb = nullptr;
  YH_EXPECT_TRUE(sqlite3_open_v2(user_path.c_str(), &udb, SQLITE_OPEN_READONLY, nullptr) ==
                 SQLITE_OK);
  sqlite3_stmt* stmt = nullptr;
  int count = 0;
  if (udb != nullptr) {
    if (sqlite3_prepare_v2(udb,
                           "SELECT count FROM user_freq WHERE kind='wubi' AND ctx='wqiy' "
                           "AND text='你'",
                           -1, &stmt, nullptr) == SQLITE_OK &&
        sqlite3_step(stmt) == SQLITE_ROW) {
      count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    sqlite3_close(udb);
  }
  YH_EXPECT_TRUE(count >= 1);

  std::filesystem::remove(dict_path);
  std::filesystem::remove(user_path);
  std::filesystem::remove(user_path.string() + ".bak");
  return yunhan::test::summary("engine");
}
