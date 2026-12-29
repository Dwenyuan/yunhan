cmake_minimum_required(VERSION 3.20)
project(yunhan VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(GNUInstallDirs)
find_package(PkgConfig REQUIRED)
pkg_check_modules(IBUS REQUIRED IMPORTED_TARGET ibus-1.0)
pkg_check_modules(GLIB REQUIRED IMPORTED_TARGET glib-2.0)
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)
pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)
pkg_check_modules(GTK4 IMPORTED_TARGET gtk4)

if(DEFINED ENGINE_EXEC AND NOT ENGINE_EXEC STREQUAL "")
  set(YUNHAN_ENGINE_EXEC "${ENGINE_EXEC}")
else()
  set(YUNHAN_ENGINE_EXEC "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}/yunhan-engine")
endif()

# --- 核心逻辑库（不依赖 IBus） ---
add_library(yunhan-core STATIC
  src/config/settings.cpp
  src/dict/char_to_wubi.cpp
  src/dict/dictionary_service.cpp
  src/dict/pinyin_dict.cpp
  src/dict/user_dict.cpp
  src/dict/wubi_dict.cpp
  src/engine/candidate.cpp
  src/engine/shift_detector.cpp
  src/engine/state_machine.cpp
  src/util/log.cpp
  src/util/utf8.cpp
  src/version.cpp
)
target_include_directories(yunhan-core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(yunhan-core PUBLIC
  PkgConfig::GLIB
  PkgConfig::GIO
  PkgConfig::SQLITE3
)
target_compile_options(yunhan-core PRIVATE -Wall -Wextra -Wpedantic)

# --- IBus 引擎库与可执行文件 ---
add_library(yunhan-ibus STATIC
  src/ibus/engine.cpp
)
target_link_libraries(yunhan-ibus PUBLIC
  yunhan-core
  PkgConfig::IBUS
  PkgConfig::GLIB
  PkgConfig::GIO
)
target_compile_options(yunhan-ibus PRIVATE -Wall -Wextra -Wpedantic)

add_executable(yunhan-engine
  src/main.cpp
)
target_link_libraries(yunhan-engine PRIVATE yunhan-ibus)
target_compile_options(yunhan-engine PRIVATE -Wall -Wextra -Wpedantic)

if(GTK4_FOUND)
  add_executable(yunhan-settings src/settings/main.cpp)
  target_link_libraries(yunhan-settings PRIVATE
    PkgConfig::GTK4
    PkgConfig::GLIB
    PkgConfig::GIO
  )
  target_compile_options(yunhan-settings PRIVATE -Wall -Wextra -Wpedantic)
  set(YUNHAN_SETTINGS_EXEC "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}/yunhan-settings")
  configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/data/yunhan-settings.desktop.in
    ${CMAKE_CURRENT_BINARY_DIR}/org.yunhan.Settings.desktop
    @ONLY
  )
else()
  message(WARNING "gtk4 not found; yunhan-settings will not be built")
endif()

configure_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/data/component/yunhan.xml.in
  ${CMAKE_CURRENT_BINARY_DIR}/yunhan.xml
  @ONLY
)

# --- 测试 ---
include(CTest)
option(YUNHAN_BUILD_TESTS "Build unit tests" ON)
if(YUNHAN_BUILD_TESTS AND BUILD_TESTING)
  function(yunhan_add_test name source)
    add_executable(${name} tests/${source})
    target_link_libraries(${name} PRIVATE yunhan-core)
    target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME ${name} COMMAND ${name})
  endfunction()

  yunhan_add_test(test_version test_version.cpp)
  yunhan_add_test(test_utf8 test_utf8.cpp)
  yunhan_add_test(test_candidate test_candidate.cpp)
  yunhan_add_test(test_shift_detector test_shift_detector.cpp)
  yunhan_add_test(test_wubi_dict test_wubi_dict.cpp)
  yunhan_add_test(test_pinyin_dict test_pinyin_dict.cpp)
  yunhan_add_test(test_user_dict test_user_dict.cpp)
  yunhan_add_test(test_log test_log.cpp)
  yunhan_add_test(test_state_machine test_state_machine.cpp)

  add_executable(test_engine tests/test_engine.cpp)
  target_link_libraries(test_engine PRIVATE yunhan-ibus)
  target_compile_options(test_engine PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME test_engine COMMAND test_engine)
  set_tests_properties(test_engine PROPERTIES
    ENVIRONMENT "YUNHAN_DICT_PATH=/nonexistent;YUNHAN_USER_DB_PATH=${CMAKE_CURRENT_BINARY_DIR}/test_engine_user.db;GSETTINGS_SCHEMA_DIR=${YUNHAN_TEST_SCHEMA_DIR};GSETTINGS_BACKEND=memory")

  add_executable(bench_latency tests/bench_latency.cpp)
  target_link_libraries(bench_latency PRIVATE yunhan-core)
  target_compile_options(bench_latency PRIVATE -Wall -Wextra -Wpedantic)

  # GSettings 单测：编译 schema 到构建目录
  set(YUNHAN_TEST_SCHEMA_DIR "")
  find_program(GLIB_COMPILE_SCHEMAS glib-compile-schemas)
  if(GLIB_COMPILE_SCHEMAS)
    set(YUNHAN_TEST_SCHEMA_DIR ${CMAKE_CURRENT_BINARY_DIR}/test-schemas)
    file(MAKE_DIRECTORY ${YUNHAN_TEST_SCHEMA_DIR})
    configure_file(
      ${CMAKE_CURRENT_SOURCE_DIR}/data/schemas/org.yunhan.ibus.gschema.xml
      ${YUNHAN_TEST_SCHEMA_DIR}/org.yunhan.ibus.gschema.xml
      COPYONLY
    )
    execute_process(
      COMMAND ${GLIB_COMPILE_SCHEMAS} --strict ${YUNHAN_TEST_SCHEMA_DIR}
      RESULT_VARIABLE _schema_rc
    )
    if(_schema_rc EQUAL 0)
      yunhan_add_test(test_settings test_settings.cpp)
      set_tests_properties(test_settings PROPERTIES
        ENVIRONMENT "GSETTINGS_SCHEMA_DIR=${YUNHAN_TEST_SCHEMA_DIR};GSETTINGS_BACKEND=memory")
      add_test(NAME test_settings_fallback COMMAND test_settings --fallback)
      set_tests_properties(test_settings_fallback PROPERTIES
        ENVIRONMENT "GSETTINGS_SCHEMA_DIR=/nonexistent;GSETTINGS_BACKEND=memory;XDG_DATA_HOME=/nonexistent;XDG_DATA_DIRS=/nonexistent")
      if(GTK4_FOUND)
        find_program(XVFB_RUN xvfb-run)
        find_program(DBUS_RUN_SESSION dbus-run-session)
        if(XVFB_RUN)
          set(_settings_launcher ${XVFB_RUN} -a)
          if(DBUS_RUN_SESSION)
            # 隔离会话总线，避免与用户桌面上的设置窗口实例冲突
            set(_settings_launcher ${DBUS_RUN_SESSION} -- ${XVFB_RUN} -a)
          endif()
          add_test(NAME settings_app_smoke
            COMMAND ${_settings_launcher} ${CMAKE_COMMAND} -E env
              GSETTINGS_SCHEMA_DIR=${YUNHAN_TEST_SCHEMA_DIR}
              GSETTINGS_BACKEND=memory
              YUNHAN_CHECK_SCAN=1
              YUNHAN_CONFIGURE_APP_IME=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/fake-configure-app-ime.sh
              $<TARGET_FILE:yunhan-settings> --check)
          add_test(NAME settings_app_missing_schema
            COMMAND ${_settings_launcher} ${CMAKE_COMMAND} -E env
              GSETTINGS_SCHEMA_DIR=/nonexistent
              GSETTINGS_BACKEND=memory
              XDG_DATA_HOME=/nonexistent
              XDG_DATA_DIRS=/nonexistent
              $<TARGET_FILE:yunhan-settings> --check)
          set_tests_properties(settings_app_missing_schema PROPERTIES WILL_FAIL TRUE)
        endif()
      endif()
    endif()
  endif()

  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_FOUND)
    add_test(NAME build_dict
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_build_dict.py)
    add_test(NAME configure_app_ime
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_configure_app_ime.py)
  endif()

  add_test(NAME bench_latency
    COMMAND bench_latency ${CMAKE_CURRENT_BINARY_DIR}/dict/yunhan.db)

  # IBus 集成测试需要系统 Python 的 PyGObject/IBus 绑定
  find_program(SYSTEM_PYTHON3 NAMES python3 PATHS /usr/bin NO_DEFAULT_PATH)
  if(SYSTEM_PYTHON3)
    execute_process(
      COMMAND ${SYSTEM_PYTHON3} -c "import gi; gi.require_version('IBus','1.0')"
      RESULT_VARIABLE _gi_rc
      OUTPUT_QUIET
      ERROR_QUIET
    )
    if(_gi_rc EQUAL 0)
      add_test(NAME ibus_integration
        COMMAND ${SYSTEM_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ibus_integration.py
          $<TARGET_FILE:yunhan-engine>
          ${CMAKE_CURRENT_SOURCE_DIR}/data/component/yunhan.xml.in
          ${CMAKE_CURRENT_SOURCE_DIR}/scripts/build_dict.py
          ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/wubi86_mini.tsv
          ${YUNHAN_TEST_SCHEMA_DIR})
      add_test(NAME ibus_e2e_real_dict
        COMMAND ${SYSTEM_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ibus_e2e_real_dict.py
          $<TARGET_FILE:yunhan-engine>
          ${CMAKE_CURRENT_SOURCE_DIR}/data/component/yunhan.xml.in
          ${CMAKE_CURRENT_BINARY_DIR}/dict/yunhan.db
          ${YUNHAN_TEST_SCHEMA_DIR})
    endif()
  endif()
endif()

# --- 安装（系统级；用户级安装用 scripts/install-user.sh） ---
install(TARGETS yunhan-engine RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(GTK4_FOUND)
  install(TARGETS yunhan-settings RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.yunhan.Settings.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
endif()
install(PROGRAMS scripts/configure-app-ime.py
  DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/yunhan)
install(PROGRAMS scripts/configure-app-ime.py
  DESTINATION ${CMAKE_INSTALL_BINDIR}
  RENAME yunhan-configure-app-ime)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/yunhan.xml
  DESTINATION ${CMAKE_INSTALL_DATADIR}/ibus/component)
install(FILES data/schemas/org.yunhan.ibus.gschema.xml
  DESTINATION ${CMAKE_INSTALL_DATADIR}/glib-2.0/schemas)
install(FILES data/icons/yunhan.svg
  DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(DIRECTORY data/icons/hicolor/
  DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor)
install(FILES data/THIRD_PARTY.md LICENSE NOTICE
  DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/yunhan)
install(FILES LICENSES/BSD-3-Clause.txt LICENSES/Apache-2.0.txt LICENSES/OFL-1.1.txt
  DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/yunhan/LICENSES)
install(CODE "
  if(EXISTS \"${CMAKE_CURRENT_BINARY_DIR}/dict/yunhan.db\")
    file(INSTALL DESTINATION \"${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_DATADIR}/yunhan/dict\"
      TYPE FILE FILES \"${CMAKE_CURRENT_BINARY_DIR}/dict/yunhan.db\")
  else()
    message(WARNING \"dictionary ${CMAKE_CURRENT_BINARY_DIR}/dict/yunhan.db not found; not installed\")
  endif()
")
install(CODE "
  execute_process(
    COMMAND glib-compile-schemas --strict ${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_DATADIR}/glib-2.0/schemas
    RESULT_VARIABLE _rc
    ERROR_QUIET
  )
  if(NOT _rc EQUAL 0)
    message(WARNING \"glib-compile-schemas failed for ${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_DATADIR}/glib-2.0/schemas\")
  endif()
")
