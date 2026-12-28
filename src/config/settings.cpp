#include "settings.h"

#include <gio/gio.h>

#include <string>
#include <utility>

namespace yunhan {
namespace {

constexpr const char* kSchemaId = "org.yunhan.ibus";

std::string safe_string(GSettings* settings, const char* key, const char* fallback) {
  gchar* value = g_settings_get_string(settings, key);
  std::string result = (value != nullptr && *value != '\0') ? value : fallback;
  g_free(value);
  return result;
}

}  // namespace

SettingsStore::SettingsStore() {
  GSettingsSchemaSource* source = g_settings_schema_source_get_default();
  if (source == nullptr) {
    return;
  }
  GSettingsSchema* schema = g_settings_schema_source_lookup(source, kSchemaId, TRUE);
  if (schema == nullptr) {
    return;
  }
  settings_ = g_settings_new_full(schema, nullptr, nullptr);
  g_settings_schema_unref(schema);
}

SettingsStore::~SettingsStore() {
  if (settings_ != nullptr) {
    if (changed_handler_ != 0) {
      g_signal_handler_disconnect(settings_, changed_handler_);
      changed_handler_ = 0;
    }
    g_object_unref(settings_);
    settings_ = nullptr;
  }
}

void SettingsStore::set_on_changed(ChangedCallback callback) {
  on_changed_ = std::move(callback);
  if (settings_ != nullptr && changed_handler_ == 0) {
    changed_handler_ = g_signal_connect_data(
        settings_, "changed", G_CALLBACK(+[](GSettings*, const gchar*, gpointer data) {
          auto* self = static_cast<SettingsStore*>(data);
          if (self != nullptr && self->on_changed_) {
            self->on_changed_();
          }
        }),
        this, nullptr, static_cast<GConnectFlags>(0));
  }
}

Settings SettingsStore::snapshot() const {
  Settings cfg;
  if (settings_ == nullptr) {
    return cfg;
  }
  gint page_size = g_settings_get_int(settings_, "page-size");
  if (page_size >= 1 && page_size <= 16) {
    cfg.page_size = page_size;
  }
  cfg.show_wubi_code = g_settings_get_boolean(settings_, "show-wubi-code") != FALSE;
  cfg.left_shift_action = safe_string(settings_, "left-shift-action", "toggle-chinese-english");
  cfg.remember_input_mode =
      g_settings_get_boolean(settings_, "remember-input-mode") != FALSE;
  cfg.enter_action = safe_string(settings_, "enter-action", "commit-first");
  cfg.debug_log = g_settings_get_boolean(settings_, "debug-log") != FALSE;
  return cfg;
}

void SettingsStore::set_show_wubi_code(bool value) {
  if (settings_ == nullptr) {
    return;
  }
  g_settings_set_boolean(settings_, "show-wubi-code", value ? TRUE : FALSE);
}

}  // namespace yunhan
