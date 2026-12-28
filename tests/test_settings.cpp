#include <gio/gio.h>

#include <cstring>

#include "config/settings.h"
#include "test_framework.h"

using namespace yunhan;

int main(int argc, char** argv) {
  const bool fallback = argc > 1 && std::strcmp(argv[1], "--fallback") == 0;
  int changes = 0;
  SettingsStore store;

  if (fallback) {
    YH_EXPECT_TRUE(!store.available());
    const Settings s = store.snapshot();
    YH_EXPECT_EQ(s.page_size, 9);
    YH_EXPECT_TRUE(s.show_wubi_code);
    YH_EXPECT_EQ(s.left_shift_action, std::string("toggle-chinese-english"));
    YH_EXPECT_TRUE(s.remember_input_mode);
    YH_EXPECT_EQ(s.enter_action, std::string("commit-first"));
    YH_EXPECT_TRUE(!s.debug_log);
    store.set_show_wubi_code(false);  // 无 schema 时安全 no-op
    return yunhan::test::summary("settings_fallback");
  }

  YH_EXPECT_TRUE(store.available());
  Settings s = store.snapshot();
  YH_EXPECT_EQ(s.page_size, 9);
  YH_EXPECT_TRUE(s.show_wubi_code);
  YH_EXPECT_TRUE(s.left_shift_toggles());
  YH_EXPECT_TRUE(s.remember_input_mode);
  YH_EXPECT_TRUE(s.enter_commit_first());
  YH_EXPECT_TRUE(!s.debug_log);

  store.set_on_changed([&changes]() { ++changes; });

  store.set_show_wubi_code(false);
  s = store.snapshot();
  YH_EXPECT_TRUE(!s.show_wubi_code);
  while (g_main_context_iteration(nullptr, FALSE)) {
  }
  YH_EXPECT_TRUE(changes >= 1);

  GSettings* gs = g_settings_new("org.yunhan.ibus");
  g_settings_set_int(gs, "page-size", 7);
  g_settings_set_string(gs, "left-shift-action", "disabled");
  g_settings_set_boolean(gs, "remember-input-mode", FALSE);
  g_settings_set_string(gs, "enter-action", "commit-raw");
  g_settings_set_boolean(gs, "debug-log", TRUE);
  while (g_main_context_iteration(nullptr, FALSE)) {
  }
  s = store.snapshot();
  YH_EXPECT_EQ(s.page_size, 7);
  YH_EXPECT_TRUE(!s.left_shift_toggles());
  YH_EXPECT_TRUE(!s.remember_input_mode);
  YH_EXPECT_TRUE(!s.enter_commit_first());
  YH_EXPECT_TRUE(s.debug_log);
  g_object_unref(gs);

  return yunhan::test::summary("settings");
}
