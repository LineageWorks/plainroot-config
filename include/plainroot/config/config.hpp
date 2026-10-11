#ifndef PLAINROOT_CONFIG_CONFIG_HPP
#define PLAINROOT_CONFIG_CONFIG_HPP

#include <plainroot/config/config.h>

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
  plainroot_config_diagnostics *handle_ = nullptr;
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

/* Resolve a file-valued configuration member relative to the root config file.
 * Absolute paths are normalized but never rebased. */
std::string resolve_path(const Document &document, std::string_view path);

}  // namespace plainroot::config

#endif
