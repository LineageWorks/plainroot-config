#include "internal.hpp"
#include "reload_watch_set.hpp"

#include <plainroot/config/config.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;
using plainroot::config::detail::WatchSet;

void set_error(char *buffer, size_t size, const std::string &message) {
  if (buffer == nullptr || size == 0) return;
  const size_t count = std::min(size - 1, message.size());
  std::memcpy(buffer, message.data(), count);
  buffer[count] = '\0';
}

void clear_error(char *buffer, size_t size) {
  if (buffer != nullptr && size != 0) buffer[0] = '\0';
}

plainroot_config_result_v1 map_watch_result(
    plainroot_core_fs_result_v1 result) {
  switch (result) {
    case PLAINROOT_CORE_FS_OK:
      return PLAINROOT_CONFIG_RESULT_OK;
    case PLAINROOT_CORE_FS_INVALID_ARGUMENT:
      return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
    case PLAINROOT_CORE_FS_OUT_OF_MEMORY:
      return PLAINROOT_CONFIG_RESULT_OUT_OF_MEMORY;
    case PLAINROOT_CORE_FS_BUSY:
      return PLAINROOT_CONFIG_RESULT_BUSY;
    case PLAINROOT_CORE_FS_WRONG_THREAD:
      return PLAINROOT_CONFIG_RESULT_WRONG_THREAD;
    default:
      return PLAINROOT_CONFIG_RESULT_IO_ERROR;
  }
}

struct OwnedLoadOptions {
  bool present = false;
  plainroot_config_load_options_v1 value{};
  std::vector<std::string> roots;
  std::vector<const char *> root_pointers;

  bool copy(const plainroot_config_load_options_v1 *options) {
    if (options == nullptr) return true;
    if (options->struct_size < sizeof(plainroot_config_load_options_v1) ||
        (options->include_root_count != 0 && options->include_roots == nullptr))
      return false;
    value = *options;
    roots.reserve(options->include_root_count);
    for (size_t index = 0; index < options->include_root_count; ++index) {
      if (options->include_roots[index] == nullptr) return false;
      roots.emplace_back(options->include_roots[index]);
    }
    present = true;
    return true;
  }

  const plainroot_config_load_options_v1 *get() {
    if (!present) return nullptr;
    root_pointers.clear();
    root_pointers.reserve(roots.size());
    for (const auto &root : roots) root_pointers.push_back(root.c_str());
    value.include_roots = root_pointers.empty() ? nullptr : root_pointers.data();
    value.include_root_count = root_pointers.size();
    return &value;
  }
};

std::string watch_config_path(const char *path, std::string &error) {
  std::error_code ec;
  const auto absolute = std::filesystem::absolute(path, ec);
  if (ec) {
    error = "unable to make configuration path absolute";
    return {};
  }
  // Keep the final path component lexical so replacing a symlink or using an
  // atomic-save rename is observed by the parent/name watcher.
  return absolute.lexically_normal().string();
}

plainroot_config_result_v1 validate_document(
    plainroot_config_reload_validator_v1 validator,
    const plainroot_config_document *document, void *user_data,
    char *error_buffer, size_t error_buffer_size) {
  if (validator == nullptr) return PLAINROOT_CONFIG_RESULT_OK;
  try {
    return validator(document, user_data, error_buffer, error_buffer_size);
  } catch (...) {
    set_error(error_buffer, error_buffer_size,
              "configuration validator raised an exception");
    return PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR;
  }
}

std::vector<std::filesystem::path> document_watch_paths(
    const std::string &root_path, const plainroot_config_document *document) {
  std::vector<std::filesystem::path> paths;
  paths.reserve(document->source_dependencies.size() + 1);
  paths.emplace_back(root_path);
  paths.insert(paths.end(), document->source_dependencies.begin(),
               document->source_dependencies.end());
  return paths;
}

std::vector<std::string> dependency_keys(
    const plainroot_config_document *document) {
  std::vector<std::string> keys;
  keys.reserve(document->source_dependencies.size());
  for (const auto &path : document->source_dependencies)
    keys.push_back(path.lexically_normal().native());
  std::sort(keys.begin(), keys.end());
  keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
  return keys;
}

using ConfigDocumentPtr = std::unique_ptr<
    plainroot_config_document, decltype(&::plainroot_config_document_destroy)>;

/* Expand the live watch set before reading candidate sources. Re-read until
 * both the dependency graph and watched contents stay stable, then validate
 * and prune obsolete subscriptions. */
plainroot_config_result_v1 load_stable_document(
    const std::string &path,
    const plainroot_config_load_options_v1 *load_options,
    ConfigDocumentPtr candidate,
    WatchSet *watchers,
    plainroot_config_reload_validator_v1 validator, void *validator_data,
    plainroot_config_document **document_output, char *error_buffer,
    size_t error_buffer_size) {
  constexpr size_t kMaximumStabilizationPasses = 8;
  if (document_output == nullptr || watchers == nullptr || candidate == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  *document_output = nullptr;
  for (size_t pass = 0; pass < kMaximumStabilizationPasses; ++pass) {
    std::string watch_error;
    auto watch_result = watchers->add_paths(
        document_watch_paths(path, candidate.get()), &watch_error);
    if (watch_result != PLAINROOT_CORE_FS_OK) {
      set_error(error_buffer, error_buffer_size, watch_error);
      return map_watch_result(watch_result);
    }

    plainroot_config_document *verified_raw = nullptr;
    std::vector<std::filesystem::path> attempted_dependencies;
    const auto load_result = plainroot::config::detail::load_lua_document(
        path.c_str(), load_options, &verified_raw, &attempted_dependencies,
        error_buffer, error_buffer_size);
    if (load_result != PLAINROOT_CONFIG_RESULT_OK) {
      std::string ignored_error;
      watchers->add_paths(attempted_dependencies, &ignored_error);
      return load_result;
    }
    ConfigDocumentPtr verified(verified_raw,
                               ::plainroot_config_document_destroy);

    const auto verified_paths = document_watch_paths(path, verified.get());
    watch_result = watchers->add_paths(verified_paths, &watch_error);
    if (watch_result != PLAINROOT_CORE_FS_OK) {
      set_error(error_buffer, error_buffer_size, watch_error);
      return map_watch_result(watch_result);
    }

    bool changed = false;
    bool unavailable = false;
    size_t dispatched = 0;
    const auto dispatch_result = watchers->dispatch(
        0, &dispatched, &changed, &unavailable);
    if (dispatch_result != PLAINROOT_CORE_FS_OK) {
      set_error(error_buffer, error_buffer_size,
                "unable to dispatch configuration source watchers");
      return map_watch_result(dispatch_result);
    }
    if (unavailable) changed = true;

    const bool same_dependencies =
        dependency_keys(candidate.get()) == dependency_keys(verified.get());
    if (same_dependencies && !changed) {
      const auto validation_result = validate_document(
          validator, verified.get(), validator_data, error_buffer,
          error_buffer_size);
      if (validation_result != PLAINROOT_CONFIG_RESULT_OK)
        return validation_result;
      const auto retain_result = watchers->retain_paths(verified_paths,
                                                        &watch_error);
      if (retain_result != PLAINROOT_CORE_FS_OK) {
        set_error(error_buffer, error_buffer_size, watch_error);
        return map_watch_result(retain_result);
      }
      *document_output = verified.release();
      return PLAINROOT_CONFIG_RESULT_OK;
    }

    candidate = std::move(verified);
  }

  set_error(error_buffer, error_buffer_size,
            "configuration sources kept changing while subscriptions were updated");
  return PLAINROOT_CONFIG_RESULT_BUSY;
}

}  // namespace

struct PLAINROOT_CONFIG_INTERNAL plainroot_config_reloadable_document {
  ~plainroot_config_reloadable_document() {
    ::plainroot_config_document_destroy(current);
  }

  std::string path;
  OwnedLoadOptions load_options;
  std::unique_ptr<WatchSet> watchers;
  plainroot_config_document *current = nullptr;
  plainroot_config_reload_validator_v1 validator = nullptr;
  void *validator_data = nullptr;
  std::thread::id owner_thread = std::this_thread::get_id();
  Clock::time_point deadline{};
  uint32_t debounce_milliseconds = PLAINROOT_CONFIG_RELOAD_DEFAULT_DEBOUNCE_MS;
  uint64_t generation = 0;
  bool pending = false;
};

extern "C" plainroot_config_result_v1
plainroot_config_reloadable_document_create_v1(
    const char *path, const plainroot_config_load_options_v1 *load_options,
    uint32_t debounce_milliseconds,
    plainroot_config_reload_validator_v1 validator, void *user_data,
    plainroot_config_reloadable_document **output, char *error_buffer,
    size_t error_buffer_size) {
  clear_error(error_buffer, error_buffer_size);
  if (output != nullptr) *output = nullptr;
  if (path == nullptr || output == nullptr || debounce_milliseconds > 60000)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;

  try {
    auto reloadable = std::make_unique<plainroot_config_reloadable_document>();
    if (!reloadable->load_options.copy(load_options))
      return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
    reloadable->debounce_milliseconds =
        debounce_milliseconds == 0
            ? PLAINROOT_CONFIG_RELOAD_DEFAULT_DEBOUNCE_MS
            : debounce_milliseconds;
    reloadable->validator = validator;
    reloadable->validator_data = user_data;

    std::string path_error;
    reloadable->path = watch_config_path(path, path_error);
    if (reloadable->path.empty()) {
      set_error(error_buffer, error_buffer_size, path_error);
      return PLAINROOT_CONFIG_RESULT_IO_ERROR;
    }

    std::unique_ptr<WatchSet> root_guard_owner;
    std::string watch_error;
    const auto watch_result = WatchSet::create(
        {std::filesystem::path(reloadable->path)}, &root_guard_owner,
        &watch_error);
    if (watch_result != PLAINROOT_CORE_FS_OK) {
      set_error(error_buffer, error_buffer_size, watch_error);
      return map_watch_result(watch_result);
    }

    plainroot_config_document *seed = nullptr;
    const auto load_result = ::plainroot_config_document_load_lua_v1(
        reloadable->path.c_str(), reloadable->load_options.get(),
        &seed, error_buffer, error_buffer_size);
    if (load_result != PLAINROOT_CONFIG_RESULT_OK) return load_result;
    ConfigDocumentPtr seed_owner(seed,
                                 ::plainroot_config_document_destroy);
    const auto stable_result = load_stable_document(
        reloadable->path, reloadable->load_options.get(),
        std::move(seed_owner), root_guard_owner.get(), validator, user_data,
        &reloadable->current, error_buffer, error_buffer_size);
    if (stable_result != PLAINROOT_CONFIG_RESULT_OK) return stable_result;
    reloadable->watchers = std::move(root_guard_owner);

    reloadable->generation = 1;
    *output = reloadable.release();
    return PLAINROOT_CONFIG_RESULT_OK;
  } catch (const std::bad_alloc &) {
    set_error(error_buffer, error_buffer_size,
              "out of memory creating reloadable configuration");
    return PLAINROOT_CONFIG_RESULT_OUT_OF_MEMORY;
  } catch (const std::exception &exception) {
    set_error(error_buffer, error_buffer_size, exception.what());
    return PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR;
  } catch (...) {
    set_error(error_buffer, error_buffer_size,
              "unexpected reloadable configuration failure");
    return PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR;
  }
}

extern "C" int
plainroot_config_reloadable_document_notification_fd_v1(
    const plainroot_config_reloadable_document *reloadable) {
  return reloadable == nullptr || reloadable->watchers == nullptr
             ? -1
             : reloadable->watchers->notification_fd();
}

extern "C" int32_t
plainroot_config_reloadable_document_next_timeout_ms_v1(
    const plainroot_config_reloadable_document *reloadable) {
  if (reloadable == nullptr || !reloadable->pending) return -1;
  const auto now = Clock::now();
  if (now >= reloadable->deadline) return 0;
  const auto remaining = reloadable->deadline - now;
  auto milliseconds =
      std::chrono::duration_cast<std::chrono::milliseconds>(remaining);
  if (milliseconds < remaining) ++milliseconds;
  return static_cast<int32_t>(std::min<int64_t>(
      milliseconds.count(), std::numeric_limits<int32_t>::max()));
}

extern "C" plainroot_config_result_v1
plainroot_config_reloadable_document_dispatch_v1(
    plainroot_config_reloadable_document *reloadable, size_t maximum_events,
    size_t *events_dispatched, uint8_t *reloaded, char *error_buffer,
    size_t error_buffer_size) {
  clear_error(error_buffer, error_buffer_size);
  size_t local_dispatched = 0;
  size_t *dispatched_output =
      events_dispatched == nullptr ? &local_dispatched : events_dispatched;
  *dispatched_output = 0;
  if (reloaded != nullptr) *reloaded = 0;
  if (reloadable == nullptr || reloaded == nullptr)
    return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  if (std::this_thread::get_id() != reloadable->owner_thread)
    return PLAINROOT_CONFIG_RESULT_WRONG_THREAD;
  try {
    bool unavailable = false;
    bool changed = false;
    const auto watch_result = reloadable->watchers->dispatch(
        maximum_events, dispatched_output, &changed, &unavailable);
    if (changed) {
      reloadable->pending = true;
      reloadable->deadline =
          Clock::now() +
          std::chrono::milliseconds(reloadable->debounce_milliseconds);
    }
    if (unavailable) {
      reloadable->pending = true;
      reloadable->deadline =
          Clock::now() +
          std::chrono::milliseconds(reloadable->debounce_milliseconds);
    }
    if (watch_result != PLAINROOT_CORE_FS_OK) {
      if (watch_result == PLAINROOT_CORE_FS_WRONG_THREAD)
        return PLAINROOT_CONFIG_RESULT_WRONG_THREAD;
      set_error(error_buffer, error_buffer_size,
                "unable to dispatch configuration file watcher");
      return map_watch_result(watch_result);
    }
    if (unavailable) {
      std::string watch_error;
      const auto refresh_result = reloadable->watchers->add_paths(
          document_watch_paths(reloadable->path, reloadable->current),
          &watch_error);
      if (refresh_result != PLAINROOT_CORE_FS_OK) {
        set_error(error_buffer, error_buffer_size, watch_error);
        return map_watch_result(refresh_result);
      }
    }
    if (!reloadable->pending || Clock::now() < reloadable->deadline)
      return PLAINROOT_CONFIG_RESULT_OK;

    reloadable->pending = false;
    plainroot_config_document* seed = nullptr;
    std::vector<std::filesystem::path> attempted_dependencies;
    const auto load_result = plainroot::config::detail::load_lua_document(
        reloadable->path.c_str(), reloadable->load_options.get(), &seed,
        &attempted_dependencies, error_buffer, error_buffer_size);
    if (load_result != PLAINROOT_CONFIG_RESULT_OK) {
      std::string ignored_error;
      reloadable->watchers->add_paths(
          document_watch_paths(reloadable->path, reloadable->current),
          &ignored_error);
      reloadable->watchers->add_paths(attempted_dependencies, &ignored_error);
      return load_result;
    }

    ConfigDocumentPtr seed_owner(seed, ::plainroot_config_document_destroy);
    plainroot_config_document* candidate = nullptr;
    const auto stable_result =
        load_stable_document(reloadable->path, reloadable->load_options.get(),
                             std::move(seed_owner), reloadable->watchers.get(),
                             reloadable->validator, reloadable->validator_data,
                             &candidate, error_buffer, error_buffer_size);
    if (stable_result != PLAINROOT_CONFIG_RESULT_OK) {
      std::string ignored_error;
      reloadable->watchers->add_paths(
          document_watch_paths(reloadable->path, reloadable->current),
          &ignored_error);
      return stable_result;
    }

    auto* previous = reloadable->current;
    reloadable->current = candidate;
    if (reloadable->generation != std::numeric_limits<uint64_t>::max())
      ++reloadable->generation;
    ::plainroot_config_document_destroy(previous);
    *reloaded = 1;
    return PLAINROOT_CONFIG_RESULT_OK;
  } catch (const std::bad_alloc&) {
    set_error(error_buffer, error_buffer_size,
              "out of memory dispatching configuration reload");
    return PLAINROOT_CONFIG_RESULT_OUT_OF_MEMORY;
  } catch (const std::exception& exception) {
    set_error(error_buffer, error_buffer_size, exception.what());
    return PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR;
  } catch (...) {
    set_error(error_buffer, error_buffer_size,
              "unexpected configuration reload failure");
    return PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR;
  }
}

extern "C" const plainroot_config_document*
plainroot_config_reloadable_document_current_v1(
    const plainroot_config_reloadable_document* reloadable) {
  return reloadable == nullptr ? nullptr : reloadable->current;
}

extern "C" uint64_t plainroot_config_reloadable_document_generation_v1(
    const plainroot_config_reloadable_document* reloadable) {
  return reloadable == nullptr ? 0 : reloadable->generation;
}

extern "C" plainroot_config_result_v1
plainroot_config_reloadable_document_destroy_v1(
    plainroot_config_reloadable_document *reloadable) {
  if (reloadable == nullptr) return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  if (std::this_thread::get_id() != reloadable->owner_thread)
    return PLAINROOT_CONFIG_RESULT_WRONG_THREAD;
  delete reloadable;
  return PLAINROOT_CONFIG_RESULT_OK;
}
