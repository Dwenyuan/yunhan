#include <sqlite3.h>

#include <filesystem>
#include <string>
#include <vector>

#include "dict/dictionary_service.h"
#include "dict/pinyin_dict.h"
#include "engine/state_machine.h"
#include "test_framework.h"

using namespace yunhan;

namespace {

std::filesystem::path temp_db_path(const std::string& name) {
  return std::filesystem::temp_directory_path() / ("yunhan_test_" + name + ".db");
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

bool build_pinyin_db(const std::filesystem::path& path) {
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
    INSERT INTO pinyin_syllables VALUES ('ni'), ('hao'), ('zhong'), ('guo'), ('xian'),
      ('xi'), ('an'), ('na'), ('ne'), ('ma'), ('fang'), ('fan'), ('gan');
    INSERT INTO pinyin_entries VALUES
      ('ni', '你', 1000), ('ni', '尼', 500), ('ni hao', '你好', 800),
      ('ni hao ma', '你好吗', 500), ('hao', '好', 900),
      ('xian', '先', 900), ('xi an', '西安', 700), ('xi', '西', 600), ('an', '安', 600),
      ('na', '拿', 400), ('ne', '呢', 300), ('zhong guo', '中国', 1000),
      ('zhong', '中', 800), ('guo', '国', 800), ('fang an', '方案', 500),
      ('', '空', 100), ('ni', '', 100);
    INSERT INTO wubi_entries(code, text, weight) VALUES ('wqiy', '你', 100), ('vbg', '好', 100),
      ('wqvb', '你好', 80), ('khlg', '中国', 80), ('trnt', '我', 100);
    INSERT INTO char_wubi VALUES ('你', 'wqiy'), ('好', 'vbg'), ('中', 'kh'),
      ('国', 'lg'), ('我', 'trnt');
  )SQL";
  const bool ok = exec_sql(db, sql);
  sqlite3_close(db);
  return ok;
}

}  // namespace

int main() {
  const auto path = temp_db_path("pinyin_dict");
  YH_EXPECT_TRUE(build_pinyin_db(path));

  sqlite3* db = nullptr;
  YH_EXPECT_TRUE(sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK);
  PinyinDict dict;
  std::string error;
  YH_EXPECT_TRUE(dict.load(db, &error));
  YH_EXPECT_EQ(dict.size(), std::size_t{15});
  YH_EXPECT_EQ(dict.syllable_count(), std::size_t{13});

  // 完整单音节：精确查询，不包含多音节词
  auto ni = dict.query("ni");
  YH_EXPECT_EQ(ni.size(), std::size_t{2});
  YH_EXPECT_EQ(ni[0].commit_text, std::string("你"));
  YH_EXPECT_EQ(ni[1].commit_text, std::string("尼"));
  YH_EXPECT_EQ(ni[0].query_key, std::string("ni"));
  YH_EXPECT_TRUE(ni[0].source == Source::Pinyin);
  YH_EXPECT_TRUE(ni[0].annotation.empty());

  // 完整切分：ni hao / zhong guo
  auto nihao = dict.query("nihao");
  YH_EXPECT_EQ(nihao.size(), std::size_t{1});
  YH_EXPECT_EQ(nihao[0].commit_text, std::string("你好"));
  YH_EXPECT_EQ(nihao[0].query_key, std::string("ni hao"));
  YH_EXPECT_EQ(nihao[0].score, 1000.0);  // 800 + 200*(2-1)

  auto zg = dict.query("zhongguo");
  YH_EXPECT_EQ(zg.size(), std::size_t{1});
  YH_EXPECT_EQ(zg[0].commit_text, std::string("中国"));

  // 末尾未完整音节：前缀补全
  auto nih = dict.query("nih");
  YH_EXPECT_EQ(nih.size(), std::size_t{2});
  YH_EXPECT_EQ(nih[0].commit_text, std::string("你好"));
  YH_EXPECT_EQ(nih[1].commit_text, std::string("你好吗"));
  YH_EXPECT_TRUE(nih[0].score > nih[1].score);

  auto niha = dict.query("niha");
  YH_EXPECT_EQ(niha.size(), std::size_t{2});
  YH_EXPECT_EQ(niha[0].commit_text, std::string("你好"));

  // 无完整音节：按单音节前缀查询，只返回单字
  auto n = dict.query("n");
  YH_EXPECT_EQ(n.size(), std::size_t{4});
  YH_EXPECT_EQ(n[0].commit_text, std::string("你"));
  for (const auto& candidate : n) {
    YH_EXPECT_TRUE(candidate.query_key.find(' ') == std::string::npos);
  }

  // 多切分：xian = xian / xi an
  auto xian = dict.query("xian");
  YH_EXPECT_EQ(xian.size(), std::size_t{2});
  bool has_xian_first = false;
  bool has_xian_city = false;
  for (const auto& candidate : xian) {
    if (candidate.commit_text == "先") has_xian_first = true;
    if (candidate.commit_text == "西安") has_xian_city = true;
  }
  YH_EXPECT_TRUE(has_xian_first);
  YH_EXPECT_TRUE(has_xian_city);

  // 等长多切分排序（fang an / fan gan）与多音词命中
  auto fangan = dict.query("fangan");
  YH_EXPECT_EQ(fangan.size(), std::size_t{1});
  YH_EXPECT_EQ(fangan[0].commit_text, std::string("方案"));

  // 非法输入
  YH_EXPECT_TRUE(dict.query("zzz").empty());
  YH_EXPECT_TRUE(dict.query("NI").empty());
  YH_EXPECT_TRUE(dict.query("").empty());
  YH_EXPECT_TRUE(dict.query(std::string(33, 'a')).empty());
  sqlite3_close(db);

  // DictionaryService 混合查询 + 标注 + StateMachine 端到端
  {
    const auto user_path = temp_db_path("pinyin_user.db");
    DictionaryService service(path, user_path);
    auto pinyin = service.query_pinyin("ni");
    YH_EXPECT_EQ(pinyin.size(), std::size_t{2});
    YH_EXPECT_EQ(pinyin[0].commit_text, std::string("你"));
    YH_EXPECT_EQ(service.wubi_annotation("你"), std::string("wqiy"));
    YH_EXPECT_EQ(service.wubi_annotation("你好"), std::string("wqvb"));
    YH_EXPECT_EQ(service.wubi_annotation("中国"), std::string("khlg"));

    StateMachine sm(service);
    Settings cfg;
    std::vector<std::string> commits;
    CommitCallback commit = [&](std::string s) { commits.push_back(std::move(s)); };
    auto press = [&](char c) {
      KeyEvent ev;
      ev.keysym = static_cast<uint32_t>(static_cast<unsigned char>(c));
      ev.unicode = ev.keysym;
      return sm.on_key(ev, cfg, commit);
    };
    YH_EXPECT_TRUE(press('n'));
    YH_EXPECT_TRUE(press('i'));
    YH_EXPECT_EQ(sm.result().preedit, std::string("ni"));
    YH_EXPECT_EQ(sm.result().candidates.selected_candidate()->display_text,
                 std::string("你  wqiy"));
    YH_EXPECT_EQ(sm.result().candidates.selected_candidate()->commit_text, std::string("你"));
    YH_EXPECT_TRUE(press('h'));
    YH_EXPECT_EQ(sm.result().candidates.page_first()->commit_text, std::string("你好"));
    YH_EXPECT_EQ(sm.result().candidates.page_first()->display_text,
                 std::string("你好  wqvb"));
    KeyEvent space;
    space.keysym = ' ';
    space.unicode = ' ';
    YH_EXPECT_TRUE(sm.on_key(space, cfg, commit));
    YH_EXPECT_EQ(commits.size(), std::size_t{1});
    YH_EXPECT_EQ(commits[0], std::string("你好"));
  }


  // 缺表/错误分支：error 指针可空
  {
    const auto bad_path = temp_db_path("pinyin_bad_schema");
    std::filesystem::remove(bad_path);
    sqlite3* rw = nullptr;
    YH_EXPECT_TRUE(sqlite3_open(bad_path.c_str(), &rw) == SQLITE_OK);
    YH_EXPECT_TRUE(exec_sql(rw, R"SQL(
      CREATE TABLE pinyin_syllables (syllable TEXT PRIMARY KEY) WITHOUT ROWID;
    )SQL"));
    sqlite3_close(rw);
    sqlite3* ro = nullptr;
    YH_EXPECT_TRUE(sqlite3_open_v2(bad_path.c_str(), &ro, SQLITE_OPEN_READONLY, nullptr) ==
                   SQLITE_OK);
    PinyinDict bad;
    std::string err;
    YH_EXPECT_TRUE(!bad.load(ro, &err));  // 缺 pinyin_entries
    YH_EXPECT_TRUE(!err.empty());
    YH_EXPECT_TRUE(!bad.load(ro, nullptr));
    sqlite3_close(ro);
    std::filesystem::remove(bad_path);

    const auto empty_path = temp_db_path("pinyin_empty_schema");
    std::filesystem::remove(empty_path);
    sqlite3* edb = nullptr;
    YH_EXPECT_TRUE(sqlite3_open(empty_path.c_str(), &edb) == SQLITE_OK);
    YH_EXPECT_TRUE(exec_sql(edb, "CREATE TABLE unrelated(x INTEGER);"));
    sqlite3_close(edb);
    YH_EXPECT_TRUE(sqlite3_open_v2(empty_path.c_str(), &ro, SQLITE_OPEN_READONLY, nullptr) ==
                   SQLITE_OK);
    err.clear();
    YH_EXPECT_TRUE(!bad.load(ro, &err));  // 缺 pinyin_syllables
    YH_EXPECT_TRUE(!err.empty());
    YH_EXPECT_TRUE(!bad.load(ro, nullptr));
    sqlite3_close(ro);
    std::filesystem::remove(empty_path);
  }

  // 单前缀切分数量上限 16 触发截断
  {
    const auto many_path = temp_db_path("pinyin_many_seg");
    std::filesystem::remove(many_path);
    sqlite3* db2 = nullptr;
    YH_EXPECT_TRUE(sqlite3_open(many_path.c_str(), &db2) == SQLITE_OK);
    YH_EXPECT_TRUE(exec_sql(db2, R"SQL(
      CREATE TABLE pinyin_syllables (syllable TEXT PRIMARY KEY) WITHOUT ROWID;
      CREATE TABLE pinyin_entries (
        pinyin TEXT NOT NULL, text TEXT NOT NULL, weight INTEGER NOT NULL DEFAULT 0,
        PRIMARY KEY (pinyin, text)) WITHOUT ROWID;
      INSERT INTO pinyin_syllables VALUES ('a'), ('aa');
      INSERT INTO pinyin_entries VALUES ('aa', '啊', 100);
    )SQL"));
    sqlite3_close(db2);
    sqlite3* ro2 = nullptr;
    YH_EXPECT_TRUE(sqlite3_open_v2(many_path.c_str(), &ro2, SQLITE_OPEN_READONLY, nullptr) ==
                   SQLITE_OK);
    PinyinDict many;
    std::string err2;
    YH_EXPECT_TRUE(many.load(ro2, &err2));
    (void)many.query("aaaaaaaa");
    sqlite3_close(ro2);
    std::filesystem::remove(many_path);
  }

  std::filesystem::remove(path);
  std::filesystem::remove(temp_db_path("pinyin_user.db"));
  std::filesystem::remove(temp_db_path("pinyin_user.db").string() + ".bak");
  return yunhan::test::summary("pinyin_dict");
}
