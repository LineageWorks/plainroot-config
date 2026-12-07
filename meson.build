project(
  'plainroot-config', ['c', 'cpp'], version: '0.3.0',
  license: 'LGPL-3.0-or-later',
  license_files: ['LICENSE', 'COPYING'],
  meson_version: '>= 1.3.0',
  default_options: ['warning_level=3', 'c_std=c11', 'cpp_std=c++23'],
)

lua_dep = dependency(
  'lua5.5', 'lua55', 'lua-5.5', 'lua', 'lua5.4', 'lua54', 'lua-5.4',
  version: ['>= 5.4', '< 5.6'],
  method: 'pkg-config',
)
core_dep = dependency('plainroot-core', version: '>= 0.12.0', required: true)

inc = include_directories('include', 'src')
lib = shared_library(
  'plainroot-config',
  ['src/lua_loader.cpp', 'src/value_api.cpp', 'src/cpp_wrapper.cpp', 'src/schema.cpp',
   'src/reload.cpp', 'src/reload_watch_set.cpp', 'src/reload_wrapper.cpp'],
  include_directories: inc,
  dependencies: [lua_dep, core_dep],
  cpp_args: ['-DPLAINROOT_CONFIG_BUILD'],
  install: true,
  version: meson.project_version(),
  soversion: '1',
)

install_headers('include/plainroot/config/config.h', subdir: 'plainroot/config')
install_headers('include/plainroot/config/config.hpp', subdir: 'plainroot/config')

reload_test = executable(
  'plainroot-config-reload-test',
  'tests/reload_test.cpp',
  link_with: lib,
  include_directories: include_directories('include'),
  install: false,
  build_by_default: get_option('build_tests'),
)
test('transactional configuration reload', reload_test)

reload_c_api_test = executable(
  'plainroot-config-reload-c-api-test',
  'tests/reload_c_api_test.c',
  link_with: lib,
  include_directories: include_directories('include'),
  install: false,
  build_by_default: get_option('build_tests'),
)
test('C reload API', reload_c_api_test)

confined_lua_test = executable(
  'plainroot-config-confined-lua-test',
  'tests/confined_lua_test.cpp',
  link_with: lib,
  include_directories: include_directories('include'),
  dependencies: [core_dep],
  install: false,
  build_by_default: get_option('build_tests'),
)
test('Lua sources stay within the directory grant', confined_lua_test)

pkg = import('pkgconfig')
pkg.generate(
  lib,
  name: 'plainroot-config',
  description: 'Typed Lua configuration loading and schema validation for PlainrootDE',
  subdirs: '.',
  requires: [lua_dep, core_dep],
)
