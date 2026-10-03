#pragma once

#include <lattice/config/config.h>

#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct lattice_config_value {
  lattice_config_value_type_v1 type = LATTICE_CONFIG_VALUE_EMPTY_TABLE;
  bool boolean = false;
  int64_t integer = 0;
  double number = 0.0;
  std::string string;
  std::vector<std::unique_ptr<lattice_config_value>> array;
  std::vector<std::pair<std::string, std::unique_ptr<lattice_config_value>>>
      object;
};

struct lattice_config_document {
  std::filesystem::path source_path;
  std::unique_ptr<lattice_config_value> root;
};

struct lattice_config_diagnostics {
  std::vector<std::pair<std::string, std::string>> entries;
};
