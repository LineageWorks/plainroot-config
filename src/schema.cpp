#include "internal.hpp"

#include <algorithm>
#include <cmath>
#include <compare>
#include <span>
#include <string>

namespace {

std::string child_path(const std::string &base, const std::string &name) {
  if (base.empty()) return name;
  return base + "." + name;
}

void issue(plainroot_config_diagnostics *diagnostics, const std::string &path,
           const std::string &message) {
  diagnostics->entries.emplace_back(path.empty() ? "$" : path, message);
}

std::partial_ordering compare_numeric_bound(const plainroot_config_value& value,
                                            double bound) {
  if (value.type == PLAINROOT_CONFIG_VALUE_NUMBER)
    return value.number <=> bound;
  if (std::isnan(bound)) return std::partial_ordering::unordered;
  // Only convert a bound inside the signed 64-bit range. Keeping the value
  // integral preserves adjacent integers even beyond double's precision.
  if (bound < -0x1p63) return std::partial_ordering::greater;
  if (bound >= 0x1p63) return std::partial_ordering::less;
  const auto integer_order = value.integer <=> static_cast<int64_t>(bound);
  if (integer_order != 0) return integer_order;
  return std::trunc(bound) <=> bound;
}

void validate_node(const plainroot_config_value *value,
                   const plainroot_config_schema_node_v1 &schema,
                   const std::string &path,
                   plainroot_config_diagnostics *diagnostics, unsigned depth) {
  if (depth > 64) { issue(diagnostics, path, "schema nesting limit exceeded"); return; }
  if (value == nullptr) { issue(diagnostics, path, "value is missing"); return; }
  auto actual = value->type;
  bool matches = actual == schema.type;
  if (actual == PLAINROOT_CONFIG_VALUE_EMPTY_TABLE &&
      (schema.type == PLAINROOT_CONFIG_VALUE_ARRAY || schema.type == PLAINROOT_CONFIG_VALUE_OBJECT))
    matches = true;
  if (schema.type == PLAINROOT_CONFIG_VALUE_NUMBER && actual == PLAINROOT_CONFIG_VALUE_INTEGER)
    matches = true;
  if (!matches) { issue(diagnostics, path, "has the wrong value type"); return; }

  if (actual == PLAINROOT_CONFIG_VALUE_INTEGER ||
      actual == PLAINROOT_CONFIG_VALUE_NUMBER) {
    if ((schema.flags & PLAINROOT_CONFIG_SCHEMA_HAS_MINIMUM) &&
        compare_numeric_bound(*value, schema.minimum) < 0)
      issue(diagnostics, path, "is below the minimum");
    if ((schema.flags & PLAINROOT_CONFIG_SCHEMA_HAS_MAXIMUM) &&
        compare_numeric_bound(*value, schema.maximum) > 0)
      issue(diagnostics, path, "is above the maximum");
  }

  size_t count = 0;
  if (actual == PLAINROOT_CONFIG_VALUE_STRING) count = value->string.size();
  else if (actual == PLAINROOT_CONFIG_VALUE_ARRAY) count = value->array.size();
  else if (actual == PLAINROOT_CONFIG_VALUE_OBJECT) count = value->object.size();
  if ((schema.flags & PLAINROOT_CONFIG_SCHEMA_HAS_MIN_COUNT) && count < schema.minimum_count)
    issue(diagnostics, path, "contains fewer items than the minimum");
  if ((schema.flags & PLAINROOT_CONFIG_SCHEMA_HAS_MAX_COUNT) && count > schema.maximum_count)
    issue(diagnostics, path, "contains more items than the maximum");

  if (actual == PLAINROOT_CONFIG_VALUE_ARRAY && schema.element != nullptr) {
    for (size_t i = 0; i < value->array.size(); ++i)
      validate_node(value->array[i].get(), *schema.element,
          path + "[" + std::to_string(i + 1) + "]", diagnostics, depth + 1);
  }
  if (schema.type == PLAINROOT_CONFIG_VALUE_OBJECT) {
    for (const auto &member_schema :
         std::span(schema.members, schema.member_count)) {
      if (member_schema.name == nullptr) continue;
      const auto it = std::lower_bound(value->object.begin(), value->object.end(),
          member_schema.name, [](const auto &entry, const char *name) { return entry.first < name; });
      if (it == value->object.end() || it->first != member_schema.name) {
        if (member_schema.flags & PLAINROOT_CONFIG_SCHEMA_REQUIRED)
          issue(diagnostics, child_path(path, member_schema.name), "is required");
      } else {
        validate_node(it->second.get(), member_schema,
            child_path(path, member_schema.name), diagnostics, depth + 1);
      }
    }
    if (!(schema.flags & PLAINROOT_CONFIG_SCHEMA_ALLOW_UNKNOWN_KEYS)) {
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

plainroot_config_result_v1 plainroot_config_document_validate_v1(
    const plainroot_config_document *document,
    const plainroot_config_schema_node_v1 *schema,
    plainroot_config_diagnostics **diagnostics) {
  if (document == nullptr || document->root == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  return plainroot_config_value_validate_v1(document->root.get(), schema, diagnostics);
}

plainroot_config_result_v1 plainroot_config_value_validate_v1(
    const plainroot_config_value *value,
    const plainroot_config_schema_node_v1 *schema,
    plainroot_config_diagnostics **diagnostics) {
  if (value == nullptr || schema == nullptr || diagnostics == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  *diagnostics = nullptr;
  if (schema->struct_size < sizeof(plainroot_config_schema_node_v1) ||
      (schema->member_count != 0 && schema->members == nullptr))
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  try {
  auto result = std::make_unique<plainroot_config_diagnostics>();
  validate_node(value, *schema, {}, result.get(), 0);
  *diagnostics = result.release();
  return PLAINROOT_CONFIG_RESULT_OK;
  } catch (const std::bad_alloc &) {
    return PLAINROOT_CONFIG_RESULT_OUT_OF_MEMORY;
  } catch (...) {
    return PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR;
  }
}

size_t plainroot_config_diagnostics_count(const plainroot_config_diagnostics *diagnostics) {
  return diagnostics == nullptr ? 0 : diagnostics->entries.size();
}

plainroot_config_result_v1 plainroot_config_diagnostics_get(
    const plainroot_config_diagnostics *diagnostics, size_t index,
    const char **path, const char **message) {
  if (diagnostics == nullptr || path == nullptr || message == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  if (index >= diagnostics->entries.size()) return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  *path = diagnostics->entries[index].first.c_str();
  *message = diagnostics->entries[index].second.c_str();
  return PLAINROOT_CONFIG_RESULT_OK;
}

void plainroot_config_diagnostics_destroy(plainroot_config_diagnostics *diagnostics) {
  delete diagnostics;
}

}  // extern "C"
