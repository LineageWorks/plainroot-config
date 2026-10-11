project(
  'plainroot-config', ['c', 'cpp'], version: '0.1.0',
  license: 'LGPL-3.0-or-later',
  license_files: ['LICENSE', 'COPYING'],
  meson_version: '>= 1.3.0',
  default_options: ['warning_level=3', 'c_std=c11', 'cpp_std=c++23'],
)

lua_dep = dependency('lua', version: ['>= 5.4', '< 5.5'], required: true)

inc = include_directories('include', 'src')
lib = shared_library(
  'plainroot-config',
  ['src/lua_loader.cpp', 'src/value_api.cpp', 'src/cpp_wrapper.cpp', 'src/schema.cpp'],
  include_directories: inc,
  dependencies: lua_dep,
  cpp_args: ['-DPLAINROOT_CONFIG_BUILD'],
  install: true,
  version: '0.1.0',
  soversion: '1',
)

install_headers('include/plainroot/config/config.h', subdir: 'plainroot/config')
install_headers('include/plainroot/config/config.hpp', subdir: 'plainroot/config')

pkg = import('pkgconfig')
pkg.generate(
  lib,
  name: 'plainroot-config',
  description: 'Typed Lua configuration loading and schema validation for PlainrootDE',
  subdirs: '.',
  requires: ['lua >= 5.4', 'lua < 5.5'],
)
