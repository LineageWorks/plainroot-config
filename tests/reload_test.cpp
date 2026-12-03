#include <plainroot/config/config.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <string>
#include <thread>
#include <unistd.h>

namespace {

using namespace std::chrono_literals;

const plainroot_config_schema_node_v1 kValueMember{
    sizeof(plainroot_config_schema_node_v1), "value",
    PLAINROOT_CONFIG_VALUE_INTEGER, PLAINROOT_CONFIG_SCHEMA_REQUIRED,
    0.0, 0.0, 0, 0, nullptr, 0, nullptr};
const plainroot_config_schema_node_v1 kRootSchema{
    sizeof(plainroot_config_schema_node_v1), nullptr,
    PLAINROOT_CONFIG_VALUE_OBJECT, 0, 0.0, 0.0, 0, 0, &kValueMember, 1,
    nullptr};

bool validate(const plainroot::config::DocumentView &document,
              std::string *error) {
  plainroot::config::Diagnostics diagnostics;
  if (document.validate(kRootSchema, &diagnostics)) return true;
  if (error != nullptr && diagnostics.size() != 0) {
    const auto [path, message] = diagnostics.at(0);
    *error = std::string(path) + ": " + std::string(message);
  }
  return false;
}

bool write_config(const std::filesystem::path &path, std::string_view source) {
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  return file && file.write(source.data(), source.size()).good();
}

bool dispatch_until_event(plainroot::config::ReloadableDocument &document,
                          size_t *event_count = nullptr) {
  pollfd descriptor{document.notification_fd(), POLLIN, 0};
  const auto deadline = std::chrono::steady_clock::now() + 3s;
  while (std::chrono::steady_clock::now() < deadline) {
    const int ready = poll(&descriptor, 1, 250);
    if (ready < 0) return false;
    if (ready == 0) continue;
    size_t dispatched = 0;
    bool reloaded = false;
    if (document.dispatch(0, &dispatched, &reloaded) !=
        PLAINROOT_CONFIG_RESULT_OK)
      return false;
    if (dispatched != 0) {
      if (event_count != nullptr) *event_count = dispatched;
      return !reloaded;
    }
  }
  return false;
}

plainroot_config_result_v1 wait_for_reload(
    plainroot::config::ReloadableDocument &document, bool expect_success,
    std::string *error) {
  pollfd descriptor{document.notification_fd(), POLLIN, 0};
  const auto deadline = std::chrono::steady_clock::now() + 3s;
  while (std::chrono::steady_clock::now() < deadline) {
    int timeout = document.next_timeout_ms();
    if (timeout < 0) timeout = 250;
    const int ready = poll(&descriptor, 1, std::min(timeout, 250));
    if (ready < 0) return PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR;
    bool reloaded = false;
    const auto result = document.dispatch(0, nullptr, &reloaded, error);
    if (result != PLAINROOT_CONFIG_RESULT_OK) return result;
    if (reloaded)
      return expect_success ? PLAINROOT_CONFIG_RESULT_OK
                            : PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR;
  }
  return PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR;
}

int integer_value(const plainroot::config::DocumentView &document) {
  int64_t value = 0;
  return document.root().get("value").integer(&value)
             ? static_cast<int>(value)
             : -1;
}

}  // namespace

int main() {
  char temporary_template[] = "/tmp/plainroot-config-reload-XXXXXX";
  char *temporary_name = mkdtemp(temporary_template);
  if (temporary_name == nullptr) return 1;
  const std::filesystem::path root(temporary_name);
  struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
      std::error_code ignored;
      std::filesystem::remove_all(root, ignored);
    }
  } cleanup{root};

  const auto config_path = root / "settings.lua";
  // A generated layout may run past a hook interval and nest several containers.
  const auto layout_path = root / "layout.lua";
  if (!write_config(layout_path, R"(
    local labels = {}
    for i = 1, 220 do labels[i] = {type="label", text="Item " .. i} end
    local root = {type="column", children=labels}
    for i = 1, 12 do root = {type="padding", children={root}} end
    return {root=root}
  )")) return 2;
  plainroot::config::Document layout;
  if (!plainroot::config::Document::load_lua(layout_path.string(), &layout)) return 2;
  if (!write_config(config_path, "return { value = 1 }\n")) return 2;

  plainroot::config::ReloadableDocument document;
  std::string error;
  if (!plainroot::config::ReloadableDocument::create(
          config_path.string(), document, 100, validate, &error))
    return 3;
  if (document.generation() != 1 || integer_value(document.current()) != 1 ||
      document.notification_fd() < 0)
    return 4;

  // A second save before the quiet period expires should extend debounce and
  // leave only the final valid document eligible for commit.
  if (!write_config(config_path, "return { value = \"invalid\" }\n") ||
      !dispatch_until_event(document))
    return 5;
  if (document.next_timeout_ms() <= 0 || document.next_timeout_ms() > 100)
    return 6;
  std::this_thread::sleep_for(20ms);
  if (!write_config(config_path, "return { value = 2 }\n") ||
      !dispatch_until_event(document))
    return 7;
  if (document.next_timeout_ms() < 50 || document.next_timeout_ms() > 100)
    return 8;
  if (wait_for_reload(document, true, &error) != PLAINROOT_CONFIG_RESULT_OK ||
      document.generation() != 2 || integer_value(document.current()) != 2)
    return 9;

  if (!write_config(config_path, "return { value = \"still invalid\" }\n") ||
      !dispatch_until_event(document))
    return 10;
  if (wait_for_reload(document, false, &error) !=
          PLAINROOT_CONFIG_RESULT_VALIDATION_ERROR ||
      document.generation() != 2 || integer_value(document.current()) != 2 ||
      error.empty())
    return 11;

  return 0;
}
