#include "internal.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <string>

namespace {

std::string child_path(const std::string &base, const std::string &name) {
  if (base.empty()) return name;
  return base + "." + name;
}

void issue(lattice_config_diagnostics *diagnostics, const std::string &path,
           const std::string &message) {
  diagnostics->entries.emplace_back(path.empty() ? "$" : path, message);
}

void validate_node(const lattice_config_value *value,
                   const lattice_config_schema_node_v1 &schema,
                   const std::string &path,
                   lattice_config_diagnostics *diagnostics, unsigned depth) {
  if (depth > 64) { issue(diagnostics, path, "schema nesting limit exceeded"); return; }
  if (value == nullptr) { issue(diagnostics, path, "value is missing"); return; }
  auto actual = value->type;
  bool matches = actual == schema.type;
  if (actual == LATTICE_CONFIG_VALUE_EMPTY_TABLE &&
      (schema.type == LATTICE_CONFIG_VALUE_ARRAY || schema.type == LATTICE_CONFIG_VALUE_OBJECT))
    matches = true;
  if (schema.type == LATTICE_CONFIG_VALUE_NUMBER && actual == LATTICE_CONFIG_VALUE_INTEGER)
    matches = true;
  if (!matches) { issue(diagnostics, path, "has the wrong value type"); return; }

  double number = 0.0;
  bool numeric = false;
  if (actual == LATTICE_CONFIG_VALUE_INTEGER) { number = static_cast<double>(value->integer); numeric = true; }
  else if (actual == LATTICE_CONFIG_VALUE_NUMBER) { number = value->number; numeric = true; }
  if (numeric && (schema.flags & LATTICE_CONFIG_SCHEMA_HAS_MINIMUM) && number < schema.minimum)
    issue(diagnostics, path, "is below the minimum");
  if (numeric && (schema.flags & LATTICE_CONFIG_SCHEMA_HAS_MAXIMUM) && number > schema.maximum)
    issue(diagnostics, path, "is above the maximum");

  size_t count = 0;
  if (actual == LATTICE_CONFIG_VALUE_STRING) count = value->string.size();
  else if (actual == LATTICE_CONFIG_VALUE_ARRAY) count = value->array.size();
  else if (actual == LATTICE_CONFIG_VALUE_OBJECT) count = value->object.size();
  if ((schema.flags & LATTICE_CONFIG_SCHEMA_HAS_MIN_COUNT) && count < schema.minimum_count)
    issue(diagnostics, path, "contains fewer items than the minimum");
  if ((schema.flags & LATTICE_CONFIG_SCHEMA_HAS_MAX_COUNT) && count > schema.maximum_count)
    issue(diagnostics, path, "contains more items than the maximum");

  if (actual == LATTICE_CONFIG_VALUE_ARRAY && schema.element != nullptr) {
    for (size_t i = 0; i < value->array.size(); ++i)
      validate_node(value->array[i].get(), *schema.element,
          path + "[" + std::to_string(i + 1) + "]", diagnostics, depth + 1);
  }
  if (actual == LATTICE_CONFIG_VALUE_OBJECT) {
    for (const auto &member_schema :
         std::span(schema.members, schema.member_count)) {
      if (member_schema.name == nullptr) continue;
      const auto it = std::lower_bound(value->object.begin(), value->object.end(),
          member_schema.name, [](const auto &entry, const char *name) { return entry.first < name; });
      if (it == value->object.end() || it->first != member_schema.name) {
        if (member_schema.flags & LATTICE_CONFIG_SCHEMA_REQUIRED)
          issue(diagnostics, child_path(path, member_schema.name), "is required");
      } else {
        validate_node(it->second.get(), member_schema,
            child_path(path, member_schema.name), diagnostics, depth + 1);
      }
    }
    if (!(schema.flags & LATTICE_CONFIG_SCHEMA_ALLOW_UNKNOWN_KEYS)) {
      for (const auto &entry : value->object) {
        bool known = false;
        for (size_t i = 0; i < schema.member_count; ++i)
          if (schema.members[i].name != nullptr && entry.first == schema.members[i].name) { known = true; break; }
        if (!known) issue(diagnostics, child_path(path, entry.first), "is not a recognized key");
      }
    }
  }
}

}  // namespace

extern "C" {

lattice_config_result_v1 lattice_config_document_validate_v1(
    const lattice_config_document *document,
    const lattice_config_schema_node_v1 *schema,
    lattice_config_diagnostics **diagnostics) {
  if (document == nullptr || document->root == nullptr)
    return LATTICE_CONFIG_RESULT_INVALID_ARGUMENT;
  return lattice_config_value_validate_v1(document->root.get(), schema, diagnostics);
}

lattice_config_result_v1 lattice_config_value_validate_v1(
    const lattice_config_value *value,
    const lattice_config_schema_node_v1 *schema,
    lattice_config_diagnostics **diagnostics) {
  if (value == nullptr || schema == nullptr || diagnostics == nullptr)
    return LATTICE_CONFIG_RESULT_INVALID_ARGUMENT;
  *diagnostics = nullptr;
  if (schema->struct_size < sizeof(lattice_config_schema_node_v1) ||
      (schema->member_count != 0 && schema->members == nullptr))
    return LATTICE_CONFIG_RESULT_INVALID_ARGUMENT;
  try {
  auto result = std::make_unique<lattice_config_diagnostics>();
  validate_node(value, *schema, {}, result.get(), 0);
  *diagnostics = result.release();
  return LATTICE_CONFIG_RESULT_OK;
  } catch (const std::bad_alloc &) {
    return LATTICE_CONFIG_RESULT_OUT_OF_MEMORY;
  } catch (...) {
    return LATTICE_CONFIG_RESULT_INTERNAL_ERROR;
  }
}

size_t lattice_config_diagnostics_count(const lattice_config_diagnostics *diagnostics) {
  return diagnostics == nullptr ? 0 : diagnostics->entries.size();
}

lattice_config_result_v1 lattice_config_diagnostics_get(
    const lattice_config_diagnostics *diagnostics, size_t index,
    const char **path, const char **message) {
  if (diagnostics == nullptr || path == nullptr || message == nullptr)
    return LATTICE_CONFIG_RESULT_INVALID_ARGUMENT;
  if (index >= diagnostics->entries.size()) return LATTICE_CONFIG_RESULT_INVALID_VALUE;
  *path = diagnostics->entries[index].first.c_str();
  *message = diagnostics->entries[index].second.c_str();
  return LATTICE_CONFIG_RESULT_OK;
}

void lattice_config_diagnostics_destroy(lattice_config_diagnostics *diagnostics) {
  delete diagnostics;
}

}  // extern "C"
