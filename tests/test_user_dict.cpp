#include <sqlite3.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "dict/dictionary_service.h"
#include "dict/user_dict.h"
#include "engine/state_machine.h"
#include "test_framework.h"

using namespace yunhan;

namespace {

std::filesystem::path temp_path(const std::string& name) {
  return std::filesystem::temp_directory_path() / ("yunhan_test_" + name);
}

bool exec_sql(sqlite3* db, const char* sql) {
  return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

bool build_service_db(const std::filesystem::path& path) {
  std::filesystem::remove(path);
  sqlite3* db = nullptr;
  if (sqlite3_open(path.c_str(), &db) != SQLITE_OK) return false;
  const char* sql = R"SQL(
    CREATE TABLE meta (key TEXT PRIMARY KEY, value TEXT NOT NULL) WITHOUT ROWID;
    INSERT INTO meta VALUES ('schema_version', '2');
    CREATE TABLE wubi_entries (
      code TEXT NOT NULL, text TEXT NOT NULL, weight INTEGER NOT NULL DEFAULT 0,
      freq INTEGER NOT NULL DEFAULT 0,
      PRIMARY KEY (code, text)) WITHOUT ROWID;
    CREATE INDEX idx_wubi_code ON wubi_entries(code);
    CREATE TABLE char_wubi (text TEXT NOT NULL, code TEXT NOT NULL, PRIMARY KEY (text)) WITHOUT ROWID;
    CREATE TABLE pinyin_syllables (syllable TEXT PRIMARY KEY) WITHOUT ROWID;
    CREATE TABLE pinyin_entries (
      pinyin TEXT NOT NULL, text TEXT NOT NULL, weight INTEGER NOT NULL DEFAULT 0,
      PRIMARY KEY (pinyin, text)) WITHOUT ROWID;
    INSERT INTO wubi_entries(code, text, weight) VALUES ('aa', '工', 100), ('ab', '戈', 50), ('ac', '草', 40);
    INSERT INTO char_wubi VALUES ('工', 'aaaa'), ('戈', 'agnt'), ('草', 'ajf');
    INSERT INTO pinyin_syllables VALUES ('ni');
    INSERT INTO pinyin_entries VALUES ('ni', '你', 1000), ('ni', '尼', 500);
  )SQL";
  const bool ok = exec_sql(db, sql);
  sqlite3_close(db);
  return ok;
}

struct ScopedEnv {
  std::string name;
  bool had = false;
  std::string old;

  explicit ScopedEnv(const char* key)
      : name(key) {
    if (const char* value = std::getenv(key); value != nullptr) {
      had = true;
      old = value;
    }
  }
  ~ScopedEnv() {
    if (had) {
      setenv(name.c_str(), old.c_str(), 1);
    } else {
      unsetenv(name.c_str());
    }
  }
  void set(const char* value) {
    if (value != nullptr) {
      setenv(name.c_str(), value, 1);
    } else {
      unsetenv(name.c_str());
    }
  }
};

}  // namespace

int main() {
  // 1. 记录、持久化、重新加载
  {
    const auto path = temp_path("user_basic.db");
    std::filesystem::remove(path);
    std::filesystem::remove(path.string() + ".bak");

    UserDict user(path);
    YH_EXPECT_TRUE(user.load());
    YH_EXPECT_TRUE(user.persistent());
    YH_EXPECT_EQ(user.count(Source::Wubi, "wqiy", "你"), 0);
    user.record(Source::Wubi, "wqiy", "你");
    YH_EXPECT_EQ(user.count(Source::Wubi, "wqiy", "你"), 1);
    YH_EXPECT_EQ(user.count(Source::Wubi, "wqiy", "我"), 0);      // 文本区分
    YH_EXPECT_EQ(user.count(Source::Pinyin, "wqiy", "你"), 0);    // 来源区分
    YH_EXPECT_TRUE(user.has_dirty());
    YH_EXPECT_TRUE(user.flush());
    YH_EXPECT_TRUE(!user.has_dirty());

    user.record(Source::Wubi, "wqiy", "你");
    user.record(Source::Wubi, "wqiy", "你");
    YH_EXPECT_TRUE(user.flush());
    YH_EXPECT_EQ(user.count(Source::Wubi, "wqiy", "你"), 3);

    UserDict reloaded(path);
    YH_EXPECT_TRUE(reloaded.load());
    YH_EXPECT_EQ(reloaded.size(), std::size_t{1});
    YH_EXPECT_EQ(reloaded.count(Source::Wubi, "wqiy", "你"), 3);

    // 达到阈值自动刷盘
    UserDict batch(path);
    YH_EXPECT_TRUE(batch.load());
    for (std::size_t i = 0; i < UserDict::kFlushThreshold; ++i) {
      batch.record(Source::Pinyin, "ni", "字" + std::to_string(i));
    }
    YH_EXPECT_TRUE(!batch.has_dirty());
    UserDict batch_reloaded(path);
    YH_EXPECT_TRUE(batch_reloaded.load());
    YH_EXPECT_EQ(batch_reloaded.count(Source::Pinyin, "ni", "字0"), 1);
    YH_EXPECT_EQ(batch_reloaded.count(Source::Pinyin, "ni",
                                      "字" + std::to_string(UserDict::kFlushThreshold - 1)),
                 1);

    std::filesystem::remove(path);
    std::filesystem::remove(path.string() + ".bak");
  }

  // 2. 损坏文件：备份为 .bak 并以空表运行
  {
    const auto path = temp_path("user_corrupt.db");
    const auto backup = std::filesystem::path(path.string() + ".bak");
    std::filesystem::remove(path);
    std::filesystem::remove(backup);
    {
      sqlite3* dummy = nullptr;
      sqlite3_open(path.c_str(), &dummy);
      sqlite3_exec(dummy, "CREATE TABLE not_ours(x)", nullptr, nullptr, nullptr);
      sqlite3_close(dummy);
    }
    // 用随机字节覆盖，使 SQLite 判定为损坏文件
    {
      FILE* fh = std::fopen(path.c_str(), "wb");
      YH_EXPECT_TRUE(fh != nullptr);
      if (fh != nullptr) {
        std::fputs("this is not a sqlite database, just garbage bytes", fh);
        std::fclose(fh);
      }
    }
    UserDict user(path);
    YH_EXPECT_TRUE(user.load());
    YH_EXPECT_TRUE(user.persistent());
    YH_EXPECT_TRUE(std::filesystem::exists(backup));
    YH_EXPECT_EQ(user.size(), std::size_t{0});
    YH_EXPECT_EQ(user.count(Source::Wubi, "a", "工"), 0);
    user.record(Source::Wubi, "a", "工");
    YH_EXPECT_TRUE(user.flush());

    UserDict reloaded(path);
    YH_EXPECT_TRUE(reloaded.load());
    YH_EXPECT_EQ(reloaded.count(Source::Wubi, "a", "工"), 1);
    std::filesystem::remove(path);
    std::filesystem::remove(backup);
  }

  // 3. DictionaryService：用户词频提升排序并跨实例持久化
  {
    const auto db_path = temp_path("user_service_dict.db");
    const auto user_path = temp_path("user_service.db");
    std::filesystem::remove(user_path);
    std::filesystem::remove(user_path.string() + ".bak");
    YH_EXPECT_TRUE(build_service_db(db_path));

    {
      DictionaryService service(db_path, user_path);
      auto wubi = service.query_wubi("a");
      YH_EXPECT_EQ(wubi.size(), std::size_t{3});
      YH_EXPECT_EQ(wubi[0].commit_text, std::string("工"));
      service.record_selection(Source::Wubi, "ab", "戈");
      wubi = service.query_wubi("a");
      YH_EXPECT_EQ(wubi[0].commit_text, std::string("戈"));

      auto pinyin = service.query_pinyin("ni");
      YH_EXPECT_EQ(pinyin.size(), std::size_t{2});
      YH_EXPECT_EQ(pinyin[0].commit_text, std::string("你"));
      service.record_selection(Source::Pinyin, "ni", "尼");
      service.record_selection(Source::Pinyin, "ni", "尼");
      pinyin = service.query_pinyin("ni");
      YH_EXPECT_EQ(pinyin[0].commit_text, std::string("尼"));
      service.flush_user_dict();
    }
    {
      DictionaryService service(db_path, user_path);
      auto wubi = service.query_wubi("a");
      YH_EXPECT_EQ(wubi[0].commit_text, std::string("戈"));
      auto pinyin = service.query_pinyin("ni");
      YH_EXPECT_EQ(pinyin[0].commit_text, std::string("尼"));
    }

    std::filesystem::remove(db_path);
    std::filesystem::remove(user_path);
    std::filesystem::remove(user_path.string() + ".bak");
  }

  // 4. 无法打开数据库时降级为纯内存
  {
    const auto dir_path = temp_path("user_isdir.db");
    std::filesystem::remove_all(dir_path);
    std::filesystem::create_directories(dir_path);
    UserDict user(dir_path);
    YH_EXPECT_TRUE(!user.load());
    YH_EXPECT_TRUE(!user.persistent());
    YH_EXPECT_TRUE(user.loaded());
    user.record(Source::Wubi, "a", "工");
    YH_EXPECT_EQ(user.count(Source::Wubi, "a", "工"), 1);
    YH_EXPECT_TRUE(!user.flush());
    YH_EXPECT_TRUE(user.has_dirty());
    std::filesystem::remove_all(dir_path);
  }

  // 5. 写入失败时回滚并保留脏数据，恢复后可重试
  {
    const auto path = temp_path("user_flush_fail.db");
    std::filesystem::remove(path);
    std::filesystem::remove(path.string() + ".bak");
    UserDict user(path);
    YH_EXPECT_TRUE(user.load());
    YH_EXPECT_TRUE(user.flush());  // 无脏数据也应成功

    sqlite3* external = nullptr;
    YH_EXPECT_TRUE(sqlite3_open(path.c_str(), &external) == SQLITE_OK);
    YH_EXPECT_TRUE(exec_sql(external,
        "CREATE TRIGGER fail_bad BEFORE INSERT ON user_freq "
        "WHEN NEW.text = 'bad' BEGIN SELECT RAISE(ABORT, 'boom'); END;"));
    user.record(Source::Wubi, "x", "bad");
    YH_EXPECT_TRUE(!user.flush());
    YH_EXPECT_TRUE(user.has_dirty());
    YH_EXPECT_EQ(user.count(Source::Wubi, "x", "bad"), 1);
    YH_EXPECT_TRUE(exec_sql(external, "DROP TRIGGER fail_bad;"));
    sqlite3_close(external);
    YH_EXPECT_TRUE(user.flush());
    YH_EXPECT_TRUE(!user.has_dirty());

    UserDict reloaded(path);
    YH_EXPECT_TRUE(reloaded.load());
    YH_EXPECT_EQ(reloaded.count(Source::Wubi, "x", "bad"), 1);
    std::filesystem::remove(path);
    std::filesystem::remove(path.string() + ".bak");
  }


  // 6. default_db_path 环境变量优先级
  {
    ScopedEnv db_env("YUNHAN_USER_DB_PATH");
    ScopedEnv xdg_env("XDG_DATA_HOME");
    ScopedEnv home_env("HOME");

    db_env.set("/tmp/custom-user.db");
    YH_EXPECT_EQ(UserDict::default_db_path(), std::filesystem::path("/tmp/custom-user.db"));
    db_env.set(nullptr);
    xdg_env.set("/tmp/xdg-data");
    YH_EXPECT_EQ(UserDict::default_db_path(),
                 std::filesystem::path("/tmp/xdg-data/yunhan/user.db"));
    xdg_env.set(nullptr);
    home_env.set("/tmp/home-dir");
    YH_EXPECT_EQ(UserDict::default_db_path(),
                 std::filesystem::path("/tmp/home-dir/.local/share/yunhan/user.db"));
    home_env.set(nullptr);
    YH_EXPECT_EQ(UserDict::default_db_path().string(), std::string("./yunhan/user.db"));
  }

  // 7. 加载时跳过 NULL / 未知 kind，重复 load() 幂等
  {
    const auto path = temp_path("user_unknown_kind.db");
    std::filesystem::remove(path);
    std::filesystem::remove(path.string() + ".bak");
    sqlite3* db = nullptr;
    YH_EXPECT_TRUE(sqlite3_open(path.c_str(), &db) == SQLITE_OK);
    YH_EXPECT_TRUE(exec_sql(db, R"SQL(
      CREATE TABLE user_freq(kind TEXT, ctx TEXT, text TEXT, count INTEGER);
      INSERT INTO user_freq VALUES (NULL, 'a', 'x', 1);
      INSERT INTO user_freq VALUES ('unknown', 'a', 'x', 2);
      INSERT INTO user_freq VALUES ('wubi', 'wq', '你', 3);
    )SQL"));
    sqlite3_close(db);

    UserDict user(path);
    YH_EXPECT_TRUE(user.load());
    YH_EXPECT_TRUE(user.load());
    YH_EXPECT_EQ(user.size(), std::size_t{1});
    YH_EXPECT_EQ(user.count(Source::Wubi, "wq", "你"), 3);
    std::filesystem::remove(path);
  }

  // 8. record() 首次调用会隐式加载
  {
    const auto path = temp_path("user_auto_load.db");
    std::filesystem::remove(path);
    std::filesystem::remove(path.string() + ".bak");
    UserDict user(path);
    YH_EXPECT_TRUE(!user.loaded());
    user.record(Source::Wubi, "a", "工");
    YH_EXPECT_TRUE(user.loaded());
    YH_EXPECT_TRUE(user.persistent());
    YH_EXPECT_TRUE(user.flush());
    std::filesystem::remove(path);
  }

  // 9. 备份路径被占用时 load() 失败并降级为内存模式
  {
    const auto path = temp_path("user_backup_blocked.db");
    const auto backup = std::filesystem::path(path.string() + ".bak");
    std::filesystem::remove(path);
    std::filesystem::remove_all(backup);
    std::filesystem::create_directories(backup);
    {
      FILE* fh = std::fopen((backup / "keep").c_str(), "wb");
      YH_EXPECT_TRUE(fh != nullptr);
      if (fh != nullptr) std::fclose(fh);
    }
    {
      FILE* fh = std::fopen(path.c_str(), "wb");
      YH_EXPECT_TRUE(fh != nullptr);
      if (fh != nullptr) {
        std::fputs("corrupt bytes", fh);
        std::fclose(fh);
      }
    }
    UserDict user(path);
    YH_EXPECT_TRUE(!user.load());
    YH_EXPECT_TRUE(!user.persistent());
    user.record(Source::Wubi, "a", "工");
    YH_EXPECT_EQ(user.count(Source::Wubi, "a", "工"), 1);
    YH_EXPECT_TRUE(!user.flush());
    std::filesystem::remove(path);
    std::filesystem::remove_all(backup);
  }

  // 10. SELECT 阶段发现表结构不兼容：同样备份并重建
  {
    const auto path = temp_path("user_bad_schema.db");
    const auto backup = std::filesystem::path(path.string() + ".bak");
    std::filesystem::remove(path);
    std::filesystem::remove(backup);
    {
      sqlite3* db = nullptr;
      YH_EXPECT_TRUE(sqlite3_open(path.c_str(), &db) == SQLITE_OK);
      YH_EXPECT_TRUE(exec_sql(db, "CREATE TABLE user_freq(x INTEGER);"));
      sqlite3_close(db);
    }
    UserDict user(path);
    YH_EXPECT_TRUE(user.load());
    YH_EXPECT_TRUE(std::filesystem::exists(backup));
    YH_EXPECT_EQ(user.size(), std::size_t{0});
    user.record(Source::Wubi, "a", "工");
    YH_EXPECT_TRUE(user.flush());
    std::filesystem::remove(path);
    std::filesystem::remove(backup);
  }

  // 11. 数据库被独占锁定时 flush 失败，解锁后可重试
  {
    const auto path = temp_path("user_locked.db");
    std::filesystem::remove(path);
    std::filesystem::remove(path.string() + ".bak");
    UserDict user(path);
    YH_EXPECT_TRUE(user.load());
    sqlite3* external = nullptr;
    YH_EXPECT_TRUE(sqlite3_open(path.c_str(), &external) == SQLITE_OK);
    YH_EXPECT_TRUE(exec_sql(external, "BEGIN EXCLUSIVE;"));
    user.record(Source::Wubi, "x", "锁");
    YH_EXPECT_TRUE(!user.flush());
    YH_EXPECT_TRUE(user.has_dirty());
    YH_EXPECT_TRUE(exec_sql(external, "ROLLBACK;"));
    sqlite3_close(external);
    YH_EXPECT_TRUE(user.flush());
    YH_EXPECT_TRUE(!user.has_dirty());
    std::filesystem::remove(path);
  }

  // 12. 写入前表被删除导致 prepare 失败：回滚并保留脏数据
  {
    const auto path = temp_path("user_drop_table.db");
    std::filesystem::remove(path);
    std::filesystem::remove(path.string() + ".bak");
    UserDict user(path);
    YH_EXPECT_TRUE(user.load());
    sqlite3* external = nullptr;
    YH_EXPECT_TRUE(sqlite3_open(path.c_str(), &external) == SQLITE_OK);
    YH_EXPECT_TRUE(exec_sql(external, "DROP TABLE user_freq;"));
    user.record(Source::Wubi, "x", "表");
    YH_EXPECT_TRUE(!user.flush());
    YH_EXPECT_TRUE(user.has_dirty());
    YH_EXPECT_TRUE(exec_sql(external, R"SQL(
      CREATE TABLE user_freq (
        kind TEXT NOT NULL, ctx TEXT NOT NULL, text TEXT NOT NULL,
        count INTEGER NOT NULL DEFAULT 0, updated_at INTEGER NOT NULL,
        PRIMARY KEY (kind, ctx, text)) WITHOUT ROWID;
    )SQL"));
    sqlite3_close(external);
    YH_EXPECT_TRUE(user.flush());
    YH_EXPECT_TRUE(!user.has_dirty());
    std::filesystem::remove(path);
  }

  return yunhan::test::summary("user_dict");
}
