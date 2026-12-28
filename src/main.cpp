#include <glib-unix.h>
#include <ibus.h>

#include <csignal>
#include <cstdio>

#include "ibus/engine.h"
#include "version.h"

namespace {

gboolean handle_quit_signal(gpointer /*user_data*/) {
  ibus_quit();
  return G_SOURCE_REMOVE;
}

}  // namespace

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;

  ibus_init();

  IBusBus* bus = ibus_bus_new();
  if (bus == nullptr || !ibus_bus_is_connected(bus)) {
    std::fprintf(stderr, "yunhan-engine %.*s: cannot connect to ibus-daemon\n",
                 static_cast<int>(yunhan::version().size()), yunhan::version().data());
    if (bus != nullptr) {
      g_object_unref(bus);
    }
    return 1;
  }

  IBusFactory* factory = ibus_factory_new(ibus_bus_get_connection(bus));
  ibus_factory_add_engine(factory, "yunhan", YUNHAN_TYPE_ENGINE);

  // ibus-daemon 通过 component 的 <name> 作为总线名找到引擎工厂。
  if (ibus_bus_request_name(bus, "org.yunhan.IBus", 0) == 0) {
    std::fprintf(stderr, "yunhan-engine: failed to request bus name org.yunhan.IBus\n");
    g_object_unref(factory);
    g_object_unref(bus);
    return 1;
  }

  // 收到 SIGTERM/SIGINT 时退出主循环，让引擎对象析构并刷盘（也便于覆盖率落盘）。
  g_unix_signal_add(SIGTERM, handle_quit_signal, nullptr);
  g_unix_signal_add(SIGINT, handle_quit_signal, nullptr);

  ibus_main();

  g_object_unref(factory);
  g_object_unref(bus);
  return 0;
}
