#include "internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace {
plainroot_config_value *create_value(plainroot_config_value_type_v1 type) noexcept {
  try {
    auto *value = new plainroot_config_value();
    value->type = type;
    return value;
  } catch (...) { return nullptr; }
}
}  // namespace

extern "C" {

uint32_t plainroot_config_abi_version(void) { return PLAINROOT_CONFIG_ABI_VERSION; }

void plainroot_config_document_destroy(plainroot_config_document *document) {
  delete document;
}

const char *plainroot_config_document_source_path(
    const plainroot_config_document *document) {
  return document == nullptr ? nullptr : document->source_path.c_str();
}

const plainroot_config_value *plainroot_config_document_root(
    const plainroot_config_document *document) {
  return document == nullptr ? nullptr : document->root.get();
}

plainroot_config_value_type_v1 plainroot_config_value_type(
    const plainroot_config_value *value) {
  return value == nullptr ? PLAINROOT_CONFIG_VALUE_EMPTY_TABLE : value->type;
}

plainroot_config_value *plainroot_config_value_create_array(void) {
  return create_value(PLAINROOT_CONFIG_VALUE_ARRAY);
}

plainroot_config_value *plainroot_config_value_create_object(void) {
  return create_value(PLAINROOT_CONFIG_VALUE_OBJECT);
}

plainroot_config_value *plainroot_config_value_create_boolean(uint8_t boolean) {
  auto *value = create_value(PLAINROOT_CONFIG_VALUE_BOOLEAN);
  if (value != nullptr) {
    value->boolean = boolean != 0;
  }
  return value;
}

plainroot_config_value *plainroot_config_value_create_integer(int64_t integer) {
  auto *value = create_value(PLAINROOT_CONFIG_VALUE_INTEGER);
  if (value != nullptr) {
    value->integer = integer;
  }
  return value;
}

plainroot_config_value *plainroot_config_value_create_number(double number) {
  if (!std::isfinite(number)) return nullptr;
  auto *value = create_value(PLAINROOT_CONFIG_VALUE_NUMBER);
  if (value != nullptr) {
    value->number = number;
  }
  return value;
}

plainroot_config_value *plainroot_config_value_create_string(const char *utf8,
                                                          size_t length) {
  if (utf8 == nullptr && length != 0) return nullptr;
  try {
    auto *value = create_value(PLAINROOT_CONFIG_VALUE_STRING);
    if (value == nullptr) return nullptr;
    if (length != 0) value->string.assign(utf8, length);
    return value;
  } catch (...) { return nullptr; }
}

void plainroot_config_value_destroy(plainroot_config_value *value) { delete value; }

plainroot_config_result_v1 plainroot_config_array_append(
    plainroot_config_value *array, plainroot_config_value *element) {
  if (array == nullptr || element == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  if (array->type != PLAINROOT_CONFIG_VALUE_ARRAY)
    return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  try {
    array->array.reserve(array->array.size() + 1);
    array->array.emplace_back(element);
  }
  catch (...) { return PLAINROOT_CONFIG_RESULT_OUT_OF_MEMORY; }
  return PLAINROOT_CONFIG_RESULT_OK;
}

plainroot_config_result_v1 plainroot_config_object_set(
    plainroot_config_value *object, const char *key, size_t key_length,
    plainroot_config_value *member) {
  if (object == nullptr || key == nullptr || member == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  if (object->type != PLAINROOT_CONFIG_VALUE_OBJECT ||
      std::memchr(key, '\0', key_length) != nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  try {
    std::string name(key, key_length);
    const auto it = std::lower_bound(object->object.begin(), object->object.end(),
        name, [](const auto &entry, const std::string &value) { return entry.first < value; });
    if (it != object->object.end() && it->first == name)
      return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
    const auto position = static_cast<size_t>(it - object->object.begin());
    object->object.reserve(object->object.size() + 1);
    object->object.insert(object->object.begin() + static_cast<std::ptrdiff_t>(position),
        {std::move(name), std::unique_ptr<plainroot_config_value>(member)});
  } catch (...) { return PLAINROOT_CONFIG_RESULT_OUT_OF_MEMORY; }
  return PLAINROOT_CONFIG_RESULT_OK;
}

size_t plainroot_config_value_size(const plainroot_config_value *value) {
  if (value == nullptr) return 0;
  if (value->type == PLAINROOT_CONFIG_VALUE_ARRAY) return value->array.size();
  if (value->type == PLAINROOT_CONFIG_VALUE_OBJECT) return value->object.size();
  if (value->type == PLAINROOT_CONFIG_VALUE_EMPTY_TABLE) return 0;
  return 0;
}

plainroot_config_result_v1 plainroot_config_value_boolean(
    const plainroot_config_value *value, uint8_t *result) {
  if (value == nullptr || result == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  if (value->type != PLAINROOT_CONFIG_VALUE_BOOLEAN)
    return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  *result = value->boolean ? 1 : 0;
  return PLAINROOT_CONFIG_RESULT_OK;
}

plainroot_config_result_v1 plainroot_config_value_integer(
    const plainroot_config_value *value, int64_t *result) {
  if (value == nullptr || result == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  if (value->type != PLAINROOT_CONFIG_VALUE_INTEGER)
    return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  *result = value->integer;
  return PLAINROOT_CONFIG_RESULT_OK;
}

plainroot_config_result_v1 plainroot_config_value_number(
    const plainroot_config_value *value, double *result) {
  if (value == nullptr || result == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  if (value->type == PLAINROOT_CONFIG_VALUE_INTEGER)
    *result = static_cast<double>(value->integer);
  else if (value->type == PLAINROOT_CONFIG_VALUE_NUMBER)
    *result = value->number;
  else
    return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  return PLAINROOT_CONFIG_RESULT_OK;
}

plainroot_config_result_v1 plainroot_config_value_string(
    const plainroot_config_value *value, const char **utf8, size_t *length) {
  if (value == nullptr || utf8 == nullptr || length == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  if (value->type != PLAINROOT_CONFIG_VALUE_STRING)
    return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  *utf8 = value->string.data();
  *length = value->string.size();
  return PLAINROOT_CONFIG_RESULT_OK;
}

plainroot_config_result_v1 plainroot_config_array_at(
    const plainroot_config_value *value, size_t index,
    const plainroot_config_value **element) {
  if (value == nullptr || element == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  if (value->type != PLAINROOT_CONFIG_VALUE_ARRAY || index >= value->array.size())
    return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  *element = value->array[index].get();
  return PLAINROOT_CONFIG_RESULT_OK;
}

plainroot_config_result_v1 plainroot_config_object_entry(
    const plainroot_config_value *value, size_t index, const char **key,
    size_t *key_length, const plainroot_config_value **member) {
  if (value == nullptr || key == nullptr || key_length == nullptr ||
      member == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  if (value->type != PLAINROOT_CONFIG_VALUE_OBJECT ||
      index >= value->object.size())
    return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  const auto &entry = value->object[index];
  *key = entry.first.data();
  *key_length = entry.first.size();
  *member = entry.second.get();
  return PLAINROOT_CONFIG_RESULT_OK;
}

plainroot_config_result_v1 plainroot_config_object_get(
    const plainroot_config_value *value, const char *key,
    const plainroot_config_value **member) {
  if (value == nullptr || key == nullptr || member == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  if (value->type != PLAINROOT_CONFIG_VALUE_OBJECT)
    return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  const auto it = std::lower_bound(value->object.begin(), value->object.end(),
      key, [](const auto &entry, const char *name) { return entry.first < name; });
  if (it == value->object.end() || it->first != key)
    return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  *member = it->second.get();
  return PLAINROOT_CONFIG_RESULT_OK;
}

}  // extern "C"
