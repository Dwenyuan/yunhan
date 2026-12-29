#include "engine.h"

#include <glib.h>
#include <string>

#include "config/settings.h"
#include "dict/dictionary_service.h"
#include "engine/key_event.h"
#include "engine/state_machine.h"
#include "util/log.h"

static void yunhan_engine_class_init(YunhanEngineClass* klass);
static void yunhan_engine_init(YunhanEngine* self);

G_DEFINE_TYPE(YunhanEngine, yunhan_engine, IBUS_TYPE_ENGINE)

namespace {

struct YunhanEngineImpl {
  YunhanEngine* self = nullptr;
  yunhan::DictionaryService dictionary;
  yunhan::StateMachine state_machine{dictionary};
  yunhan::SettingsStore settings;

  bool preedit_visible = false;
  bool lookup_visible = false;

  IBusPropList* prop_list = nullptr;
  IBusProperty* prop_input_mode = nullptr;
  IBusProperty* prop_show_wubi_code = nullptr;
  IBusProperty* prop_preferences = nullptr;
  bool prop_input_mode_checked = true;
  bool prop_show_wubi_code_checked = true;

  guint periodic_flush_id = 0;
  guint debounce_flush_id = 0;
};

YunhanEngineImpl* impl_of(YunhanEngine* self) {
  return static_cast<YunhanEngineImpl*>(self->impl);
}

void launch_settings() {
  GError* error = nullptr;
  gchar* exe = g_file_read_link("/proc/self/exe", &error);
  if (exe == nullptr) {
    if (error != nullptr) g_error_free(error);
    yunhan::log_event("preferences_not_found");
    return;
  }
  gchar* dir = g_path_get_dirname(exe);
  gchar* settings_path = g_build_filename(dir, "yunhan-settings", nullptr);
  g_free(dir);
  g_free(exe);
  if (!g_file_test(settings_path, G_FILE_TEST_IS_EXECUTABLE)) {
    g_free(settings_path);
    settings_path = g_find_program_in_path("yunhan-settings");
  }
  if (settings_path == nullptr) {
    yunhan::log_event("preferences_not_found");
    return;
  }
  gchar* argv[] = {settings_path, nullptr};
  error = nullptr;
  const gboolean spawned = g_spawn_async(nullptr, argv, nullptr, G_SPAWN_DEFAULT, nullptr,
                                         nullptr, nullptr, &error);
  if (!spawned) {
    if (error != nullptr) g_error_free(error);
    yunhan::log_event("preferences_spawn_failed");
  } else {
    yunhan::log_event("preferences_launched");
  }
  g_free(settings_path);
}

void update_preedit(IBusEngine* engine, YunhanEngineImpl* impl,
                    const yunhan::CompositionResult& result) {
  if (result.preedit.empty()) {
    if (impl->preedit_visible) {
      ibus_engine_hide_preedit_text(engine);
      impl->preedit_visible = false;
    }
    return;
  }
  IBusText* preedit = ibus_text_new_from_string(result.preedit.c_str());
  const guint cursor = static_cast<guint>(g_utf8_strlen(result.preedit.c_str(), -1));
  ibus_engine_update_preedit_text(engine, preedit, cursor, TRUE);
  impl->preedit_visible = true;
}

void update_lookup_table(IBusEngine* engine, YunhanEngineImpl* impl,
                         const yunhan::CandidateList& candidates) {
  if (candidates.empty()) {
    if (impl->lookup_visible) {
      ibus_engine_hide_lookup_table(engine);
      impl->lookup_visible = false;
    }
    return;
  }

  const guint page_size = static_cast<guint>(candidates.page_size());
  IBusLookupTable* table = ibus_lookup_table_new(page_size, 0, TRUE, FALSE);
  for (const auto& candidate : candidates.items()) {
    IBusText* text = ibus_text_new_from_string(candidate.display_text.c_str());
    if (!candidate.annotation.empty()) {
      const glong display_chars =
          g_utf8_strlen(candidate.display_text.c_str(), -1);
      const glong commit_chars = g_utf8_strlen(candidate.commit_text.c_str(), -1);
      const glong annotation_chars = g_utf8_strlen(candidate.annotation.c_str(), -1);
      const guint start = static_cast<guint>(commit_chars + 2);
      const glong end = commit_chars + 2 + annotation_chars;
      // 仅当 display_text 实际包含标注（show-wubi-code 开启）时添加属性。
      if (annotation_chars > 0 && end > static_cast<glong>(start) &&
          end <= display_chars) {
        ibus_text_append_attribute(text, IBUS_ATTR_TYPE_FOREGROUND, 0x888888, start,
                                   static_cast<gint>(end));
      }
    }
    ibus_lookup_table_append_candidate(table, text);
  }
  const guint cursor =
      static_cast<guint>(candidates.page_begin() + candidates.selected());
  ibus_lookup_table_set_cursor_pos(table, cursor);
  ibus_engine_update_lookup_table(engine, table, TRUE);
  impl->lookup_visible = true;
}

void update_ui(IBusEngine* engine, YunhanEngineImpl* impl) {
  const yunhan::CompositionResult& result = impl->state_machine.result();
  update_preedit(engine, impl, result);
  update_lookup_table(engine, impl, result.candidates);
}

IBusProperty* make_toggle_property(const char* key, const char* label, const char* tooltip,
                                   bool checked) {
  IBusText* label_text = ibus_text_new_from_string(label);
  IBusText* tooltip_text = ibus_text_new_from_string(tooltip);
  IBusProperty* prop = ibus_property_new(
      key, PROP_TYPE_TOGGLE, label_text, nullptr, tooltip_text, TRUE, TRUE,
      checked ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED, nullptr);
  if (prop != nullptr) {
    g_object_ref_sink(prop);
  }
  return prop;
}

void build_properties(IBusEngine* engine, YunhanEngineImpl* impl) {
  if (impl->prop_list != nullptr) {
    return;
  }
  const yunhan::Settings cfg = impl->settings.snapshot();
  impl->prop_input_mode_checked = impl->state_machine.chinese_mode();
  impl->prop_show_wubi_code_checked = cfg.show_wubi_code;

  impl->prop_input_mode =
      make_toggle_property("InputMode", impl->prop_input_mode_checked ? "中文" : "英文",
                           "切换中文/英文输入", impl->prop_input_mode_checked);
  impl->prop_show_wubi_code =
      make_toggle_property("ShowWubiCode", "显示五笔编码", "拼音候选旁显示五笔编码",
                           cfg.show_wubi_code);

  IBusText* label = ibus_text_new_from_string("设置");
  IBusText* tooltip = ibus_text_new_from_string("打开云汉五笔设置");
  impl->prop_preferences = ibus_property_new(
      "Preferences", PROP_TYPE_NORMAL, label, nullptr, tooltip, TRUE, TRUE,
      PROP_STATE_UNCHECKED, nullptr);
  if (impl->prop_preferences != nullptr) {
    g_object_ref_sink(impl->prop_preferences);
  }

  impl->prop_list = ibus_prop_list_new();
  if (impl->prop_list == nullptr) {
    return;
  }
  g_object_ref_sink(impl->prop_list);
  if (impl->prop_input_mode != nullptr) {
    ibus_prop_list_append(impl->prop_list, impl->prop_input_mode);
  }
  if (impl->prop_show_wubi_code != nullptr) {
    ibus_prop_list_append(impl->prop_list, impl->prop_show_wubi_code);
  }
  if (impl->prop_preferences != nullptr) {
    ibus_prop_list_append(impl->prop_list, impl->prop_preferences);
  }
  ibus_engine_register_properties(engine, impl->prop_list);
}

void update_properties(IBusEngine* engine, YunhanEngineImpl* impl) {
  if (impl->prop_input_mode != nullptr) {
    const bool checked = impl->state_machine.chinese_mode();
    if (checked != impl->prop_input_mode_checked) {
      impl->prop_input_mode_checked = checked;
      ibus_property_set_state(impl->prop_input_mode,
                              checked ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED);
      ibus_property_set_label(
          impl->prop_input_mode,
          ibus_text_new_from_string(checked ? "中文" : "英文"));
      ibus_engine_update_property(engine, impl->prop_input_mode);
    }
  }
  if (impl->prop_show_wubi_code != nullptr) {
    const bool show = impl->settings.snapshot().show_wubi_code;
    if (show != impl->prop_show_wubi_code_checked) {
      impl->prop_show_wubi_code_checked = show;
      ibus_property_set_state(impl->prop_show_wubi_code,
                              show ? PROP_STATE_CHECKED : PROP_STATE_UNCHECKED);
      ibus_engine_update_property(engine, impl->prop_show_wubi_code);
    }
  }
}

gboolean debounce_flush_cb(gpointer data) {
  auto* self = YUNHAN_ENGINE(data);
  YunhanEngineImpl* impl = impl_of(self);
  if (impl == nullptr) {
    return G_SOURCE_REMOVE;
  }
  impl->debounce_flush_id = 0;
  impl->dictionary.flush_user_dict();
  return G_SOURCE_REMOVE;
}

void schedule_user_flush(YunhanEngineImpl* impl) {
  if (impl->debounce_flush_id != 0 || !impl->dictionary.has_dirty_user_data()) {
    return;
  }
  impl->debounce_flush_id = g_timeout_add_seconds(2, debounce_flush_cb, impl->self);
}

gboolean periodic_flush_cb(gpointer data) {
  auto* self = YUNHAN_ENGINE(data);
  YunhanEngineImpl* impl = impl_of(self);
  if (impl == nullptr) {
    return G_SOURCE_REMOVE;
  }
  impl->dictionary.flush_user_dict();
  return G_SOURCE_CONTINUE;
}

void flush_now(YunhanEngineImpl* impl) {
  if (impl->debounce_flush_id != 0) {
    g_source_remove(impl->debounce_flush_id);
    impl->debounce_flush_id = 0;
  }
  impl->dictionary.flush_user_dict();
}

gboolean yunhan_engine_process_key_event(IBusEngine* engine, guint keyval, guint keycode,
                                         guint state) {
  auto* self = YUNHAN_ENGINE(engine);
  YunhanEngineImpl* impl = impl_of(self);
  if (impl == nullptr) {
    return FALSE;
  }

  yunhan::KeyEvent ev;
  const bool release = (state & IBUS_RELEASE_MASK) != 0;
  ev.type = release ? yunhan::KeyEventType::Release : yunhan::KeyEventType::Press;
  ev.keysym = keyval;
  ev.keycode = keycode;
  ev.state = state & ~static_cast<guint>(IBUS_RELEASE_MASK);
  ev.unicode = ibus_keyval_to_unicode(keyval);

  const yunhan::Settings cfg = impl->settings.snapshot();
  const bool consumed = impl->state_machine.on_key(
      ev, cfg, [engine](std::string text) {
        IBusText* ibus_text = ibus_text_new_from_string(text.c_str());
        ibus_engine_commit_text(engine, ibus_text);
      });
  update_ui(engine, impl);
  update_properties(engine, impl);
  schedule_user_flush(impl);
  return consumed ? TRUE : FALSE;
}

void yunhan_engine_property_activate(IBusEngine* engine, const gchar* prop_name,
                                     guint /*prop_state*/) {
  auto* self = YUNHAN_ENGINE(engine);
  YunhanEngineImpl* impl = impl_of(self);
  if (impl == nullptr || prop_name == nullptr) {
    return;
  }
  if (g_strcmp0(prop_name, "InputMode") == 0) {
    impl->state_machine.set_chinese_mode(!impl->state_machine.chinese_mode());
    update_properties(engine, impl);
    update_ui(engine, impl);
  } else if (g_strcmp0(prop_name, "ShowWubiCode") == 0) {
    const bool next = !impl->settings.snapshot().show_wubi_code;
    impl->settings.set_show_wubi_code(next);
    impl->state_machine.on_settings_changed(impl->settings.snapshot());
    update_properties(engine, impl);
    update_ui(engine, impl);
  } else if (g_strcmp0(prop_name, "Preferences") == 0) {
    launch_settings();
  }
}

void yunhan_engine_focus_in(IBusEngine* engine) {
  auto* self = YUNHAN_ENGINE(engine);
  YunhanEngineImpl* impl = impl_of(self);
  if (impl == nullptr) return;
  impl->state_machine.on_focus_in(impl->settings.snapshot());
  update_ui(engine, impl);
  update_properties(engine, impl);
  yunhan::log_event("focus_in");
}

void yunhan_engine_focus_out(IBusEngine* engine) {
  auto* self = YUNHAN_ENGINE(engine);
  YunhanEngineImpl* impl = impl_of(self);
  if (impl == nullptr) return;
  impl->state_machine.on_focus_out();
  flush_now(impl);
  update_ui(engine, impl);
  yunhan::log_event("focus_out");
}

void yunhan_engine_reset(IBusEngine* engine) {
  auto* self = YUNHAN_ENGINE(engine);
  YunhanEngineImpl* impl = impl_of(self);
  if (impl == nullptr) return;
  impl->state_machine.on_reset();
  update_ui(engine, impl);
  update_properties(engine, impl);
}

void yunhan_engine_enable(IBusEngine* engine) {
  auto* self = YUNHAN_ENGINE(engine);
  YunhanEngineImpl* impl = impl_of(self);
  if (impl == nullptr) return;
  yunhan::set_debug_enabled(impl->settings.snapshot().debug_log);
  yunhan::log_event("enable");
  build_properties(engine, impl);
  update_properties(engine, impl);
  update_ui(engine, impl);
}

void yunhan_engine_disable(IBusEngine* engine) {
  auto* self = YUNHAN_ENGINE(engine);
  YunhanEngineImpl* impl = impl_of(self);
  if (impl == nullptr) return;
  impl->state_machine.on_disable();
  flush_now(impl);
  update_ui(engine, impl);
  yunhan::log_event("disable");
}

void yunhan_engine_finalize(GObject* object) {
  auto* self = YUNHAN_ENGINE(object);
  YunhanEngineImpl* impl = impl_of(self);
  if (impl != nullptr) {
    if (impl->periodic_flush_id != 0) {
      g_source_remove(impl->periodic_flush_id);
      impl->periodic_flush_id = 0;
    }
    flush_now(impl);
    if (impl->prop_list != nullptr) g_object_unref(impl->prop_list);
    if (impl->prop_input_mode != nullptr) g_object_unref(impl->prop_input_mode);
    if (impl->prop_show_wubi_code != nullptr) g_object_unref(impl->prop_show_wubi_code);
    if (impl->prop_preferences != nullptr) g_object_unref(impl->prop_preferences);
    delete impl;
    self->impl = nullptr;
  }
  G_OBJECT_CLASS(yunhan_engine_parent_class)->finalize(object);
}

}  // namespace

static void yunhan_engine_class_init(YunhanEngineClass* klass) {
  auto* engine_class = IBUS_ENGINE_CLASS(klass);
  engine_class->process_key_event = yunhan_engine_process_key_event;
  engine_class->focus_in = yunhan_engine_focus_in;
  engine_class->focus_out = yunhan_engine_focus_out;
  engine_class->reset = yunhan_engine_reset;
  engine_class->enable = yunhan_engine_enable;
  engine_class->disable = yunhan_engine_disable;
  engine_class->property_activate = yunhan_engine_property_activate;

  G_OBJECT_CLASS(klass)->finalize = yunhan_engine_finalize;
}

static void yunhan_engine_init(YunhanEngine* self) {
  auto* impl = new YunhanEngineImpl();
  impl->self = self;
  self->impl = impl;
  yunhan::set_debug_enabled(impl->settings.snapshot().debug_log);
  impl->settings.set_on_changed([self]() {
    auto* current = impl_of(self);
    if (current == nullptr) return;
    const yunhan::Settings cfg = current->settings.snapshot();
    yunhan::set_debug_enabled(cfg.debug_log);
    current->state_machine.on_settings_changed(cfg);
    update_properties(IBUS_ENGINE(self), current);
    update_ui(IBUS_ENGINE(self), current);
  });
  impl->periodic_flush_id = g_timeout_add_seconds(30, periodic_flush_cb, self);
}
