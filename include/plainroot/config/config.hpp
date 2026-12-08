/**
 * @file
 * @brief C++ lifetime and value access helpers for configuration documents.
 *
 * Document and ReloadableDocument own native handles. Child values borrow the
 * active document's tree. Treat its views as expired after owner destruction
 * or a successful reload.
 */

#ifndef PLAINROOT_CONFIG_CONFIG_HPP
#define PLAINROOT_CONFIG_CONFIG_HPP

#include <plainroot/config/config.h>

#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace plainroot::config {

using ValueType = plainroot_config_value_type_v1;

class ValueView final {
 public:
  ValueView() noexcept = default;
  explicit ValueView(const plainroot_config_value *value) noexcept
      : value_(value) {}

  bool valid() const noexcept { return value_ != nullptr; }
  ValueType type() const noexcept {
    return ::plainroot_config_value_type(value_);
  }
  size_t size() const noexcept { return ::plainroot_config_value_size(value_); }
  bool boolean(bool *value) const noexcept;
  bool integer(int64_t *value) const noexcept;
  bool number(double *value) const noexcept;
  std::string_view string() const noexcept;
  ValueView at(size_t index) const noexcept;
  std::string_view key_at(size_t index) const noexcept;
  ValueView member_at(size_t index) const noexcept;
  ValueView get(std::string_view key) const;

 private:
  const plainroot_config_value *value_ = nullptr;
};

class Diagnostics final {
 public:
  Diagnostics() noexcept = default;
  ~Diagnostics() { ::plainroot_config_diagnostics_destroy(handle_); }
  Diagnostics(const Diagnostics &) = delete;
  Diagnostics &operator=(const Diagnostics &) = delete;
  Diagnostics(Diagnostics &&other) noexcept
      : handle_(std::exchange(other.handle_, nullptr)) {}
  Diagnostics &operator=(Diagnostics &&other) noexcept {
    if (this == &other) return *this;
    ::plainroot_config_diagnostics_destroy(handle_);
    handle_ = std::exchange(other.handle_, nullptr);
    return *this;
  }

  size_t size() const noexcept {
    return ::plainroot_config_diagnostics_count(handle_);
  }
  std::pair<std::string_view, std::string_view> at(size_t index) const noexcept;

 private:
  friend class Document;
  friend class DocumentView;
  plainroot_config_diagnostics *handle_ = nullptr;
};

class DocumentView final {
 public:
  DocumentView() noexcept = default;
  explicit DocumentView(const plainroot_config_document *document) noexcept
      : handle_(document) {}

  bool valid() const noexcept { return handle_ != nullptr; }
  std::string_view source_path() const noexcept;
  ValueView root() const noexcept {
    return ValueView(::plainroot_config_document_root(handle_));
  }
  bool validate(const plainroot_config_schema_node_v1 &schema,
                Diagnostics *diagnostics) const noexcept;

 private:
  const plainroot_config_document *handle_ = nullptr;
};

class Document final {
 public:
  Document() noexcept = default;
  ~Document() { ::plainroot_config_document_destroy(handle_); }
  Document(const Document &) = delete;
  Document &operator=(const Document &) = delete;
  Document(Document &&other) noexcept
      : handle_(std::exchange(other.handle_, nullptr)) {}
  Document &operator=(Document &&other) noexcept {
    if (this == &other) return *this;
    ::plainroot_config_document_destroy(handle_);
    handle_ = std::exchange(other.handle_, nullptr);
    return *this;
  }

  static bool load_lua(std::string_view path, Document *output,
                       std::string *error = nullptr,
                       const plainroot_config_load_options_v1 *options = nullptr);
  static bool load_lua_at(const plainroot_core_fs_root *root,
                          std::string_view path, Document *output,
                          std::string *error = nullptr,
                          const plainroot_config_load_options_v1 *options = nullptr);
  bool valid() const noexcept { return handle_ != nullptr; }
  std::string_view source_path() const noexcept;
  ValueView root() const noexcept {
    return ValueView(::plainroot_config_document_root(handle_));
  }
  bool validate(const plainroot_config_schema_node_v1 &schema,
                Diagnostics *diagnostics) const noexcept;

 private:
  explicit Document(plainroot_config_document *handle) noexcept
      : handle_(handle) {}
  plainroot_config_document *handle_ = nullptr;
};

using ReloadValidator =
    std::function<bool(const DocumentView &, std::string *error)>;

/* Owns the current valid document and watches its file for replacement.
 * Dispatch, use, and destruction belong to the creating thread. References
 * returned by current() are invalidated only by a successful reload. */
class ReloadableDocument final {
 public:
  ReloadableDocument() noexcept = default;
  ~ReloadableDocument();
  ReloadableDocument(const ReloadableDocument &) = delete;
  ReloadableDocument &operator=(const ReloadableDocument &) = delete;
  ReloadableDocument(ReloadableDocument &&) = delete;
  ReloadableDocument &operator=(ReloadableDocument &&) = delete;

  static bool create(std::string_view path, ReloadableDocument &output,
                     uint32_t debounce_milliseconds = 0,
                     ReloadValidator validator = {},
                     std::string *error = nullptr,
                     const plainroot_config_load_options_v1 *options = nullptr);

  int notification_fd() const noexcept;
  int32_t next_timeout_ms() const noexcept;
  plainroot_config_result_v1 dispatch(
      size_t maximum_events = 0, size_t *events_dispatched = nullptr,
      bool *reloaded = nullptr, std::string *error = nullptr);
  DocumentView current() const noexcept;
  uint64_t generation() const noexcept;
  bool valid() const noexcept { return handle_ != nullptr; }

 private:
  static plainroot_config_result_v1 validator_trampoline(
      const plainroot_config_document *document, void *user_data,
      char *error_buffer, size_t error_buffer_size) noexcept;

  plainroot_config_reloadable_document *handle_ = nullptr;
  ReloadValidator validator_;
};

/* Resolve a file-valued configuration member relative to the root config file.
 * Absolute paths are normalized but never rebased. */
std::string resolve_path(const Document &document, std::string_view path);

}  // namespace plainroot::config

#endif
