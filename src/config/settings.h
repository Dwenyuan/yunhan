#pragma once

#include <functional>
#include <string>

struct _GSettings;

namespace yunhan {

struct Settings {
  int page_size = 9;
  bool show_wubi_code = true;
  std::string left_shift_action = "toggle-chinese-english";
  bool remember_input_mode = true;
  std::string enter_action = "commit-first";
  bool debug_log = false;

  [[nodiscard]] bool left_shift_toggles() const {
    return left_shift_action == "toggle-chinese-english";
  }
  [[nodiscard]] bool enter_commit_first() const { return enter_action != "commit-raw"; }
};

class SettingsStore {
 public:
  using ChangedCallback = std::function<void()>;

  SettingsStore();
  ~SettingsStore();
  SettingsStore(const SettingsStore&) = delete;
  SettingsStore& operator=(const SettingsStore&) = delete;

  [[nodiscard]] Settings snapshot() const;
  void set_show_wubi_code(bool value);
  void set_on_changed(ChangedCallback callback);
  [[nodiscard]] bool available() const { return settings_ != nullptr; }

 private:
  _GSettings* settings_ = nullptr;
  unsigned long changed_handler_ = 0;
  ChangedCallback on_changed_;
};

}  // namespace yunhan
