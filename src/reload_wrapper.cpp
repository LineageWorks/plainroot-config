#include <plainroot/config/config.hpp>

#include "internal.hpp"

#include <algorithm>
#include <cstring>

namespace plainroot::config {
namespace {

void copy_error(char *output, size_t output_size, std::string_view message) {
  if (output == nullptr || output_size == 0) return;
  const size_t length = std::min(output_size - 1, message.size());
  std::memcpy(output, message.data(), length);
  output[length] = '\0';
}

}  // namespace

std::string_view DocumentView::source_path() const noexcept {
  const char *path = ::plainroot_config_document_source_path(handle_);
  return path == nullptr ? std::string_view{} : std::string_view(path);
}

bool DocumentView::validate(const plainroot_config_schema_node_v1 &schema,
                            Diagnostics *diagnostics) const noexcept {
  if (diagnostics == nullptr) return false;
  plainroot_config_diagnostics *result = nullptr;
  if (::plainroot_config_document_validate_v1(handle_, &schema, &result) !=
      PLAINROOT_CONFIG_RESULT_OK)
    return false;
  ::plainroot_config_diagnostics_destroy(diagnostics->handle_);
  diagnostics->handle_ = result;
  return result->entries.empty();
}

ReloadableDocument::~ReloadableDocument() {
  if (handle_ != nullptr)
    ::plainroot_config_reloadable_document_destroy_v1(handle_);
}

bool ReloadableDocument::create(
    std::string_view path, ReloadableDocument &output,
    uint32_t debounce_milliseconds, ReloadValidator validator,
    std::string *error,
    const plainroot_config_load_options_v1 *options) {
  if (output.handle_ != nullptr) return false;
  output.validator_ = std::move(validator);
  const std::string filename(path);
  char buffer[1024]{};
  plainroot_config_reloadable_document *handle = nullptr;
  const auto result = ::plainroot_config_reloadable_document_create_v1(
      filename.c_str(), options, debounce_milliseconds,
      output.validator_ ? validator_trampoline : nullptr,
      output.validator_ ? &output : nullptr, &handle, buffer, sizeof(buffer));
  if (result != PLAINROOT_CONFIG_RESULT_OK) {
    output.validator_ = {};
    if (error != nullptr)
      *error = buffer[0] == '\0' ? "unable to create reloadable configuration"
                                  : buffer;
    return false;
  }
  output.handle_ = handle;
  if (error != nullptr) error->clear();
  return true;
}

int ReloadableDocument::notification_fd() const noexcept {
  return ::plainroot_config_reloadable_document_notification_fd_v1(handle_);
}

int32_t ReloadableDocument::next_timeout_ms() const noexcept {
  return ::plainroot_config_reloadable_document_next_timeout_ms_v1(handle_);
}

plainroot_config_result_v1 ReloadableDocument::dispatch(
    size_t maximum_events, size_t *events_dispatched, bool *reloaded,
    std::string *error) {
  uint8_t did_reload = 0;
  char buffer[1024]{};
  const auto result = ::plainroot_config_reloadable_document_dispatch_v1(
      handle_, maximum_events, events_dispatched, &did_reload, buffer,
      sizeof(buffer));
  if (reloaded != nullptr) *reloaded = did_reload != 0;
  if (error != nullptr) {
    if (result == PLAINROOT_CONFIG_RESULT_OK)
      error->clear();
    else
      *error = buffer[0] == '\0' ? "configuration reload failed" : buffer;
  }
  return result;
}

DocumentView ReloadableDocument::current() const noexcept {
  return DocumentView(
      ::plainroot_config_reloadable_document_current_v1(handle_));
}

uint64_t ReloadableDocument::generation() const noexcept {
  return ::plainroot_config_reloadable_document_generation_v1(handle_);
}

plainroot_config_result_v1 ReloadableDocument::validator_trampoline(
    const plainroot_config_document *document, void *user_data,
    char *error_buffer, size_t error_buffer_size) noexcept {
  if (user_data == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  auto &self = *static_cast<ReloadableDocument *>(user_data);
  if (!self.validator_) return PLAINROOT_CONFIG_RESULT_OK;
  try {
    std::string error;
    if (self.validator_(DocumentView(document), &error))
      return PLAINROOT_CONFIG_RESULT_OK;
    copy_error(error_buffer, error_buffer_size,
               error.empty() ? "configuration validation failed" : error);
    return PLAINROOT_CONFIG_RESULT_VALIDATION_ERROR;
  } catch (...) {
    copy_error(error_buffer, error_buffer_size,
               "configuration validator raised an exception");
    return PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR;
  }
}

}  // namespace plainroot::config
