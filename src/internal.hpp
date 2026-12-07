#pragma once

#include <plainroot/config/config.h>

#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#if defined(__GNUC__) || defined(__clang__)
#define PLAINROOT_CONFIG_INTERNAL __attribute__((visibility("hidden")))
#else
#define PLAINROOT_CONFIG_INTERNAL
#endif

struct plainroot_config_value {
  plainroot_config_value_type_v1 type = PLAINROOT_CONFIG_VALUE_EMPTY_TABLE;
  bool boolean = false;
  int64_t integer = 0;
  double number = 0.0;
  std::string string;
  std::vector<std::unique_ptr<plainroot_config_value>> array;
  std::vector<std::pair<std::string, std::unique_ptr<plainroot_config_value>>>
      object;
};

struct plainroot_config_document {
  std::filesystem::path source_path;
  std::vector<std::filesystem::path> source_dependencies;
  std::unique_ptr<plainroot_config_value> root;
};

struct plainroot_config_diagnostics {
  std::vector<std::pair<std::string, std::string>> entries;
};

namespace plainroot::config::detail {
PLAINROOT_CONFIG_INTERNAL plainroot_config_result_v1 load_lua_document(
    const char *path, const plainroot_config_load_options_v1 *options,
    plainroot_config_document **document,
    std::vector<std::filesystem::path> *source_dependencies,
    char *error_buffer, size_t error_buffer_size,
    const plainroot_core_fs_root *root = nullptr);
}
