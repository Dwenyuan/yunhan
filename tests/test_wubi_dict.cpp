#include <sqlite3.h>

#include <filesystem>
#include <string>
#include <vector>

#include "dict/char_to_wubi.h"
#include "dict/dictionary_service.h"
#include "dict/wubi_dict.h"
#include "test_framework.h"

using namespace yunhan;

namespace {

std::filesystem::path temp_db_path(const std::string& name) {
  auto dir = std::filesystem::temp_directory_path();
  return dir / ("yunhan_test_" + name + ".db");
}

bool exec_sql(sqlite3* db, const char* sql) {
  char* err = nullptr;
  const int rc = sqlite3_exec(db, sql, nullptr, nullptr, &err);
  if (rc != SQLITE_OK) {
    std::string message = err != nullptr ? err : "sqlite error";
    if (err != nullptr) sqlite3_free(err);
    std::fprintf(stderr, "sqlite error: %s\n", message.c_str());
    return false;
  }
  return true;
}

bool build_fixture_db(const std::filesystem::path& path) {
  std::filesystem::remove(path);
  sqlite3* db = nullptr;
  if (sqlite3_open(path.c_str(), &db) != SQLITE_OK) {
    return false;
  }
  const char* schema = R"SQL(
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
    INSERT INTO wubi_entries(code, text, weight) VALUES ('wqiy', '你', 100);
    INSERT INTO wubi_entries(code, text, weight) VALUES ('wq', '你', 10);
    INSERT INTO wubi_entries(code, text, weight) VALUES ('wqvb', '你好', 80);
    INSERT INTO wubi_entries(code, text, weight) VALUES ('aa', '式', 80);
    INSERT INTO wubi_entries(code, text, weight) VALUES ('a', '工', 100);
    INSERT INTO wubi_entries(code, text, weight) VALUES ('aaaa', '工', 10);
    INSERT INTO wubi_entries(code, text, weight) VALUES ('vbg', '好', 100);
    INSERT INTO wubi_entries(code, text, weight) VALUES ('wwww', '人', 50);
    INSERT INTO char_wubi VALUES ('你', 'wqiy');
    INSERT INTO char_wubi VALUES ('好', 'vbg');
    INSERT INTO char_wubi VALUES ('工', 'aaaa');
    INSERT INTO char_wubi VALUES ('人', 'wwww');
  )SQL";
  const bool ok = exec_sql(db, schema);
  sqlite3_close(db);
  return ok;
}

}  // namespace

int main() {
  const auto path = temp_db_path("wubi_dict");
  YH_EXPECT_TRUE(build_fixture_db(path));

  sqlite3* db = nullptr;
  YH_EXPECT_TRUE(sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) ==
                 SQLITE_OK);
  WubiDict dict;
  std::string error;
  YH_EXPECT_TRUE(dict.load(db, &error));
  YH_EXPECT_EQ(dict.size(), std::size_t{8});

  auto wq = dict.query("wq");
  YH_EXPECT_EQ(wq.size(), std::size_t{3});
  YH_EXPECT_EQ(wq[0]->code, std::string("wq"));  // 精确码在前
  YH_EXPECT_EQ(wq[0]->text, std::string("你"));
  YH_EXPECT_EQ(wq[1]->code, std::string("wqiy"));  // 前缀组按权重降序
  YH_EXPECT_EQ(wq[1]->text, std::string("你"));
  YH_EXPECT_EQ(wq[2]->code, std::string("wqvb"));
  YH_EXPECT_EQ(wq[2]->text, std::string("你好"));

  auto exact = dict.query("wqiy");
  YH_EXPECT_EQ(exact.size(), std::size_t{1});
  YH_EXPECT_EQ(exact[0]->text, std::string("你"));

  YH_EXPECT_TRUE(dict.query("y").empty());
  YH_EXPECT_TRUE(dict.query("z").empty());
  YH_EXPECT_TRUE(dict.query("").empty());
  YH_EXPECT_TRUE(dict.query("aaaaa").empty());

  YH_EXPECT_EQ(dict.annotation_code("你"), std::string("wqiy"));  // 最长全码优先
  YH_EXPECT_EQ(dict.annotation_code("你好"), std::string("wqvb"));
  YH_EXPECT_EQ(dict.annotation_code("不存在"), std::string(""));

  CharToWubi char_map;
  YH_EXPECT_TRUE(char_map.load(db, &error));
  YH_EXPECT_EQ(char_map.lookup("你"), std::string("wqiy"));
  YH_EXPECT_EQ(char_map.lookup("好"), std::string("vbg"));
  YH_EXPECT_EQ(char_map.lookup("无"), std::string(""));
  sqlite3_close(db);

  // DictionaryService：懒加载、查询、标注、缺失文件降级
  {
    DictionaryService service(path, temp_db_path("wubi_user1.db"));
    YH_EXPECT_TRUE(service.ensure_loaded());
    YH_EXPECT_TRUE(service.loaded());
    auto candidates = service.query_wubi("wqiy");
    YH_EXPECT_EQ(candidates.size(), std::size_t{1});
    YH_EXPECT_EQ(candidates[0].commit_text, std::string("你"));
    YH_EXPECT_EQ(candidates[0].display_text, std::string("你"));
    YH_EXPECT_EQ(candidates[0].query_key, std::string("wqiy"));
    YH_EXPECT_TRUE(candidates[0].source == Source::Wubi);
    YH_EXPECT_EQ(service.wubi_annotation("你"), std::string("wqiy"));
    YH_EXPECT_EQ(service.wubi_annotation("好人"), std::string("vbg wwww"));
    YH_EXPECT_EQ(service.wubi_annotation("你好"), std::string("wqvb"));
    YH_EXPECT_TRUE(service.query_pinyin("ni").empty());
  }
  {
    DictionaryService missing(temp_db_path("definitely_missing"), temp_db_path("wubi_user2.db"));
    auto candidates = missing.query_wubi("a");
    YH_EXPECT_TRUE(candidates.empty());
    YH_EXPECT_TRUE(missing.wubi_annotation("你").empty());
  }

  std::filesystem::remove(path);
  std::filesystem::remove(temp_db_path("wubi_user1.db"));
  std::filesystem::remove(temp_db_path("wubi_user2.db"));
  std::filesystem::remove(temp_db_path("wubi_user1.db").string() + ".bak");
  std::filesystem::remove(temp_db_path("wubi_user2.db").string() + ".bak");
  // 前缀排序：全局词频优先、过滤零词频占位项；精确码保留同码顺序
  {
    const auto rank_path = temp_db_path("wubi_rank");
    std::filesystem::remove(rank_path);
    sqlite3* rdb = nullptr;
    YH_EXPECT_TRUE(sqlite3_open(rank_path.c_str(), &rdb) == SQLITE_OK);
    YH_EXPECT_TRUE(exec_sql(rdb, R"SQL(
      CREATE TABLE meta (key TEXT PRIMARY KEY, value TEXT NOT NULL) WITHOUT ROWID;
      INSERT INTO meta VALUES ('schema_version', '2');
      CREATE TABLE wubi_entries (
        code TEXT NOT NULL, text TEXT NOT NULL, weight INTEGER NOT NULL DEFAULT 0,
        freq INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (code, text)) WITHOUT ROWID;
      INSERT INTO wubi_entries VALUES
        ('a', '工', 100000, 5450), ('aa', '工作', 100000, 107925),
        ('aall', 'ª', 100000, 0), ('ak', '或', 100000, 83282),
        ('adnt', '藏', 100000, 2119),
        ('ni', '悄', 100000, 128), ('ni', '恍', 99999, 102), ('ni', '屑', 99998, 261),
        ('nihi', '尿频', 100000, 132), ('niht', '眉清目秀', 100000, 0),
        ('nihc', '𢽜', 100000, 0),
        ('qq', '甲', 100000, 0), ('qqa', '乙', 99999, 0);
    )SQL"));
    WubiDict rank_dict;
    std::string rank_error;
    YH_EXPECT_TRUE(rank_dict.load(rdb, &rank_error));
    sqlite3_close(rdb);

    auto a = rank_dict.query("a");
    YH_EXPECT_EQ(a.size(), std::size_t{4});  // 工 + 工作/或/藏；零词频 ª 被过滤
    YH_EXPECT_EQ(a[0]->text, std::string("工"));
    YH_EXPECT_EQ(a[1]->text, std::string("工作"));
    YH_EXPECT_EQ(a[2]->text, std::string("或"));
    YH_EXPECT_EQ(a[3]->text, std::string("藏"));

    auto ni = rank_dict.query("ni");
    YH_EXPECT_EQ(ni.size(), std::size_t{4});  // 精确组保留 悄/恍/屑 顺序 + 尿频
    YH_EXPECT_EQ(ni[0]->text, std::string("悄"));
    YH_EXPECT_EQ(ni[1]->text, std::string("恍"));
    YH_EXPECT_EQ(ni[2]->text, std::string("屑"));
    YH_EXPECT_EQ(ni[3]->text, std::string("尿频"));

    // 用户词频额外加分可提升前缀组中的候选
    auto boosted = rank_dict.query("a", [](const WubiEntry& e) {
      return e.text == "藏" ? 10000.0 : 0.0;
    });
    YH_EXPECT_EQ(boosted.size(), std::size_t{4});
    YH_EXPECT_EQ(boosted[0]->text, std::string("工"));  // 精确组仍在最前
    YH_EXPECT_EQ(boosted[1]->text, std::string("藏"));

    // 前缀组全为零词频时不过滤
    auto q = rank_dict.query("q");
    YH_EXPECT_EQ(q.size(), std::size_t{2});
    YH_EXPECT_EQ(q[0]->text, std::string("甲"));
    YH_EXPECT_EQ(q[1]->text, std::string("乙"));
    std::filesystem::remove(rank_path);
  }

  return yunhan::test::summary("wubi_dict");
}
