#include <gtk/gtk.h>

#include <cstring>
#include <vector>

namespace {

constexpr const char* kSchemaId = "org.yunhan.ibus";

struct DropdownBinding {
  GSettings* settings = nullptr;
  const char* key = nullptr;
  const char* const* values = nullptr;
  int count = 0;
};

void free_dropdown_binding(gpointer data) {
  auto* binding = static_cast<DropdownBinding*>(data);
  if (binding == nullptr) return;
  if (binding->settings != nullptr) g_object_unref(binding->settings);
  g_free(binding);
}

void on_switch_notify(GObject* object, GParamSpec* /*pspec*/, gpointer /*user_data*/) {
  auto* settings = G_SETTINGS(g_object_get_data(object, "settings"));
  const auto* key = static_cast<const char*>(g_object_get_data(object, "key"));
  if (settings == nullptr || key == nullptr) return;
  g_settings_set_boolean(settings, key, gtk_switch_get_active(GTK_SWITCH(object)));
}

void add_switch(GtkWidget* box, GSettings* settings, const char* key, const char* label_text) {
  GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget* label = gtk_label_new(label_text);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  gtk_widget_set_hexpand(label, TRUE);

  GtkWidget* sw = gtk_switch_new();
  gtk_switch_set_active(GTK_SWITCH(sw), g_settings_get_boolean(settings, key));
  g_object_set_data_full(G_OBJECT(sw), "settings", g_object_ref(settings), g_object_unref);
  g_object_set_data_full(G_OBJECT(sw), "key", g_strdup(key), g_free);
  g_signal_connect(sw, "notify::active", G_CALLBACK(on_switch_notify), nullptr);

  gtk_box_append(GTK_BOX(row), label);
  gtk_box_append(GTK_BOX(row), sw);
  gtk_box_append(GTK_BOX(box), row);
}

void on_spin_changed(GtkSpinButton* spin, GSettings* settings) {
  g_settings_set_int(settings, "page-size",
                     static_cast<gint>(gtk_spin_button_get_value(spin)));
}

void add_page_size(GtkWidget* box, GSettings* settings) {
  GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget* label = gtk_label_new("每页候选数（5–9）");
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  gtk_widget_set_hexpand(label, TRUE);

  GtkWidget* spin = gtk_spin_button_new_with_range(5, 9, 1);
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(spin), g_settings_get_int(settings, "page-size"));
  g_signal_connect_object(spin, "value-changed", G_CALLBACK(on_spin_changed), settings,
                          static_cast<GConnectFlags>(0));

  gtk_box_append(GTK_BOX(row), label);
  gtk_box_append(GTK_BOX(row), spin);
  gtk_box_append(GTK_BOX(box), row);
}

void on_dropdown_notify(GObject* object, GParamSpec* /*pspec*/, gpointer /*user_data*/) {
  auto* binding = static_cast<DropdownBinding*>(g_object_get_data(object, "binding"));
  if (binding == nullptr || binding->settings == nullptr || binding->key == nullptr) return;
  const guint selected = gtk_drop_down_get_selected(GTK_DROP_DOWN(object));
  if (selected < static_cast<guint>(binding->count)) {
    g_settings_set_string(binding->settings, binding->key, binding->values[selected]);
  }
}

void add_dropdown(GtkWidget* box, GSettings* settings, const char* key, const char* label_text,
                  const char* const* labels, const char* const* values, int count) {
  GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  GtkWidget* label = gtk_label_new(label_text);
  gtk_label_set_xalign(GTK_LABEL(label), 0.0f);
  gtk_widget_set_hexpand(label, TRUE);

  GtkWidget* dropdown = gtk_drop_down_new_from_strings(labels);
  gchar* current = g_settings_get_string(settings, key);
  int selected = 0;
  for (int i = 0; i < count; ++i) {
    if (g_strcmp0(current, values[i]) == 0) {
      selected = i;
      break;
    }
  }
  g_free(current);
  gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdown), static_cast<guint>(selected));

  auto* binding = g_new0(DropdownBinding, 1);
  binding->settings = G_SETTINGS(g_object_ref(settings));
  binding->key = key;
  binding->values = values;
  binding->count = count;
  g_object_set_data_full(G_OBJECT(dropdown), "binding", binding, free_dropdown_binding);
  g_signal_connect(dropdown, "notify::selected", G_CALLBACK(on_dropdown_notify), nullptr);

  gtk_box_append(GTK_BOX(row), label);
  gtk_box_append(GTK_BOX(row), dropdown);
  gtk_box_append(GTK_BOX(box), row);
}

GSettings* create_settings() {
  GSettingsSchemaSource* source = g_settings_schema_source_get_default();
  if (source == nullptr) return nullptr;
  GSettingsSchema* schema = g_settings_schema_source_lookup(source, kSchemaId, TRUE);
  if (schema == nullptr) return nullptr;
  GSettings* settings = g_settings_new_full(schema, nullptr, nullptr);
  g_settings_schema_unref(schema);
  return settings;
}

GtkWidget* build_window(GtkApplication* app, GSettings* settings) {
  GtkWidget* window = gtk_application_window_new(app);
  gtk_window_set_title(GTK_WINDOW(window), "云汉五笔设置");
  gtk_window_set_default_size(GTK_WINDOW(window), 460, 360);

  GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_widget_set_margin_top(box, 18);
  gtk_widget_set_margin_bottom(box, 18);
  gtk_widget_set_margin_start(box, 20);
  gtk_widget_set_margin_end(box, 20);

  GtkWidget* title = gtk_label_new("云汉五笔 · 输入设置");
  gtk_widget_add_css_class(title, "title-4");
  gtk_label_set_xalign(GTK_LABEL(title), 0.0f);
  gtk_widget_set_margin_bottom(title, 6);
  gtk_box_append(GTK_BOX(box), title);

  add_page_size(box, settings);
  add_switch(box, settings, "show-wubi-code", "拼音候选显示五笔编码");

  static const char* const shift_labels[] = {"左 Shift 单击切换中/英文", "禁用左 Shift 切换", nullptr};
  static const char* const shift_values[] = {"toggle-chinese-english", "disabled"};
  add_dropdown(box, settings, "left-shift-action", "左 Shift 行为", shift_labels,
               shift_values, 2);

  add_switch(box, settings, "remember-input-mode", "焦点切换后保留中/英文状态");

  static const char* const enter_labels[] = {"回车提交首候选", "回车提交原始字母", nullptr};
  static const char* const enter_values[] = {"commit-first", "commit-raw"};
  add_dropdown(box, settings, "enter-action", "回车行为", enter_labels, enter_values, 2);

  add_switch(box, settings, "debug-log", "调试日志（不记录输入内容）");

  gtk_window_set_child(GTK_WINDOW(window), box);
  g_object_set_data_full(G_OBJECT(window), "settings", settings, g_object_unref);
  return window;
}


void collect_widgets_by_type(GtkWidget* widget, GType type, std::vector<GtkWidget*>& out) {
  if (widget == nullptr) return;
  if (G_TYPE_CHECK_INSTANCE_TYPE(widget, type)) {
    out.push_back(widget);
  }
  for (GtkWidget* child = gtk_widget_get_first_child(widget); child != nullptr;
       child = gtk_widget_get_next_sibling(child)) {
    collect_widgets_by_type(child, type, out);
  }
}

bool exercise_check_bindings(GtkWidget* window, GSettings* settings) {
  std::vector<GtkWidget*> switches;
  std::vector<GtkWidget*> spins;
  std::vector<GtkWidget*> dropdowns;
  collect_widgets_by_type(window, GTK_TYPE_SWITCH, switches);
  collect_widgets_by_type(window, GTK_TYPE_SPIN_BUTTON, spins);
  collect_widgets_by_type(window, GTK_TYPE_DROP_DOWN, dropdowns);
  if (switches.size() != 3 || spins.size() != 1 || dropdowns.size() != 2) {
    return false;
  }
  static const char* const switch_keys[] = {
      "show-wubi-code", "remember-input-mode", "debug-log"};
  for (std::size_t i = 0; i < 3; ++i) {
    const bool before = g_settings_get_boolean(settings, switch_keys[i]);
    gtk_switch_set_active(GTK_SWITCH(switches[i]), !before);
    if ((g_settings_get_boolean(settings, switch_keys[i]) != FALSE) == before) {
      return false;
    }
  }
  gtk_spin_button_set_value(GTK_SPIN_BUTTON(spins[0]), 7);
  if (g_settings_get_int(settings, "page-size") != 7) {
    return false;
  }
  static const char* const dropdown_expected[][2] = {
      {"disabled", "toggle-chinese-english"},
      {"commit-raw", "commit-first"},
  };
  static const char* const dropdown_keys[] = {"left-shift-action", "enter-action"};
  for (std::size_t i = 0; i < 2; ++i) {
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdowns[i]), 1);
    gchar* value = g_settings_get_string(settings, dropdown_keys[i]);
    const bool ok = g_strcmp0(value, dropdown_expected[i][0]) == 0;
    g_free(value);
    if (!ok) return false;
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdowns[i]), 0);
    value = g_settings_get_string(settings, dropdown_keys[i]);
    const bool restored = g_strcmp0(value, dropdown_expected[i][1]) == 0;
    g_free(value);
    if (!restored) return false;
  }
  return true;
}

struct AppState {
  bool check_mode = false;
  bool ok = false;
};

void on_activate(GtkApplication* app, gpointer user_data) {
  auto* state = static_cast<AppState*>(user_data);
  GSettings* settings = create_settings();
  if (settings == nullptr) {
    if (state->check_mode) {
      state->ok = false;
      g_application_quit(G_APPLICATION(app));
      return;
    }
    GtkWidget* window = gtk_application_window_new(app);
    gtk_window_set_title(GTK_WINDOW(window), "云汉五笔设置");
    GtkWidget* label = gtk_label_new("无法加载设置 schema（org.yunhan.ibus），请重新安装云汉五笔。");
    gtk_window_set_child(GTK_WINDOW(window), label);
    gtk_window_present(GTK_WINDOW(window));
    return;
  }
  GtkWidget* window = build_window(app, settings);
  if (state->check_mode) {
    state->ok = exercise_check_bindings(window, settings);
    gtk_window_destroy(GTK_WINDOW(window));
    g_application_quit(G_APPLICATION(app));
    return;
  }
  state->ok = true;
  gtk_window_present(GTK_WINDOW(window));
}

}  // namespace

int main(int argc, char** argv) {
  AppState state;
  std::vector<char*> args;
  args.push_back(argv[0]);
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--check") == 0) {
      state.check_mode = true;
    } else {
      args.push_back(argv[i]);
    }
  }
  args.push_back(nullptr);
  GtkApplication* app =
      gtk_application_new("org.yunhan.Settings", G_APPLICATION_DEFAULT_FLAGS);
  g_signal_connect(app, "activate", G_CALLBACK(on_activate), &state);
  const int rc = g_application_run(G_APPLICATION(app), static_cast<int>(args.size()) - 1,
                                   args.data());
  g_object_unref(app);
  if (state.check_mode) {
    return state.ok ? 0 : 1;
  }
  return rc;
}
