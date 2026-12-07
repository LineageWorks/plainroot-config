#include "internal.hpp"
#include <plainroot/config/config.hpp>

namespace plainroot::config {

bool ValueView::boolean(bool *value) const noexcept {
  uint8_t result = 0;
  if (::plainroot_config_value_boolean(value_, &result) != PLAINROOT_CONFIG_RESULT_OK)
    return false;
  if (value != nullptr) *value = result != 0;
  return true;
}

bool ValueView::integer(int64_t *value) const noexcept {
  return ::plainroot_config_value_integer(value_, value) == PLAINROOT_CONFIG_RESULT_OK;
}

bool ValueView::number(double *value) const noexcept {
  return ::plainroot_config_value_number(value_, value) == PLAINROOT_CONFIG_RESULT_OK;
}

std::string_view ValueView::string() const noexcept {
  const char *data = nullptr;
  size_t length = 0;
  if (::plainroot_config_value_string(value_, &data, &length) != PLAINROOT_CONFIG_RESULT_OK)
    return {};
  return {data, length};
}

ValueView ValueView::at(size_t index) const noexcept {
  const plainroot_config_value *child = nullptr;
  return ::plainroot_config_array_at(value_, index, &child) == PLAINROOT_CONFIG_RESULT_OK
      ? ValueView(child) : ValueView();
}

std::string_view ValueView::key_at(size_t index) const noexcept {
  const char *key = nullptr;
  size_t length = 0;
  const plainroot_config_value *unused = nullptr;
  if (::plainroot_config_object_entry(value_, index, &key, &length, &unused) !=
      PLAINROOT_CONFIG_RESULT_OK) return {};
  return {key, length};
}

ValueView ValueView::member_at(size_t index) const noexcept {
  const char *unused_key = nullptr;
  size_t unused_length = 0;
  const plainroot_config_value *member = nullptr;
  return ::plainroot_config_object_entry(value_, index, &unused_key, &unused_length,
      &member) == PLAINROOT_CONFIG_RESULT_OK ? ValueView(member) : ValueView();
}

ValueView ValueView::get(std::string_view key) const {
  const std::string owned(key);
  const plainroot_config_value *member = nullptr;
  return ::plainroot_config_object_get(value_, owned.c_str(), &member) ==
      PLAINROOT_CONFIG_RESULT_OK ? ValueView(member) : ValueView();
}

std::pair<std::string_view, std::string_view> Diagnostics::at(size_t index) const noexcept {
  const char *path = nullptr;
  const char *message = nullptr;
  if (::plainroot_config_diagnostics_get(handle_, index, &path, &message) !=
      PLAINROOT_CONFIG_RESULT_OK) return {};
  return {path, message};
}

bool Document::load_lua(std::string_view path, Document *output,
                        std::string *error,
                        const plainroot_config_load_options_v1 *options) {
  if (output == nullptr) return false;
  std::string filename(path);
  plainroot_config_document *loaded = nullptr;
  char buffer[1024]{};
  const auto result = ::plainroot_config_document_load_lua_v1(filename.c_str(),
      options, &loaded, buffer, sizeof(buffer));
  if (result != PLAINROOT_CONFIG_RESULT_OK) {
    if (error != nullptr) *error = buffer[0] == '\0' ? "configuration load failed" : buffer;
    return false;
  }
  *output = Document(loaded);
  if (error != nullptr) error->clear();
  return true;
}

bool Document::load_lua_at(const plainroot_core_fs_root *root,
                           std::string_view path, Document *output,
                           std::string *error,
                           const plainroot_config_load_options_v1 *options) {
  if (output == nullptr) return false;
  if (path.find('\0') != std::string_view::npos) {
    if (error != nullptr) *error = "configuration path contains a NUL byte";
    return false;
  }
  const std::string filename(path);
  plainroot_config_document *loaded = nullptr;
  char buffer[1024]{};
  const auto result = ::plainroot_config_document_load_lua_at_v1(
      root, filename.c_str(), options, &loaded, buffer, sizeof(buffer));
  if (result != PLAINROOT_CONFIG_RESULT_OK) {
    if (error != nullptr) *error = buffer[0] == '\0' ? "configuration load failed" : buffer;
    return false;
  }
  *output = Document(loaded);
  if (error != nullptr) error->clear();
  return true;
}

std::string_view Document::source_path() const noexcept {
  const char *path = ::plainroot_config_document_source_path(handle_);
  return path == nullptr ? std::string_view{} : std::string_view(path);
}

bool Document::validate(const plainroot_config_schema_node_v1 &schema,
                        Diagnostics *diagnostics) const noexcept {
  if (diagnostics == nullptr) return false;
  plainroot_config_diagnostics *result = nullptr;
  if (::plainroot_config_document_validate_v1(handle_, &schema, &result) !=
      PLAINROOT_CONFIG_RESULT_OK) return false;
  ::plainroot_config_diagnostics_destroy(diagnostics->handle_);
  diagnostics->handle_ = result;
  return result->entries.empty();
}

std::string resolve_path(const Document &document, std::string_view path) {
  std::filesystem::path result(path);
  if (result.is_relative())
    result = std::filesystem::path(document.source_path()).parent_path() / result;
  std::error_code error;
  const auto canonical = std::filesystem::weakly_canonical(result, error);
  return (error ? result.lexically_normal() : canonical).string();
}

}  // namespace plainroot::config
