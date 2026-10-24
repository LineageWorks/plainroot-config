#include "reload_watch_set.hpp"

#include <sys/epoll.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <functional>
#include <map>
#include <memory>
#include <plainroot/core/filesystem_watch.hpp>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace plainroot::config::detail {
namespace {

using plainroot::core::filesystem::Watcher;

struct WatchedDirectory {
  std::string path;
  std::set<std::string, std::less<>> names;
  std::unique_ptr<Watcher> watcher;
};

}  // namespace

struct WatchSet::Impl {
  ~Impl() {
    if (notification_fd >= 0) close(notification_fd);
  }

  static plainroot_core_fs_result_v1 group_paths(
      const std::vector<std::filesystem::path>& paths,
      std::map<std::string, std::set<std::string, std::less<>>>* grouped_paths,
      std::string* error) {
    grouped_paths->clear();
    for (const auto& path : paths) {
      std::error_code ec;
      auto absolute = std::filesystem::absolute(path, ec);
      if (ec) {
        if (error != nullptr)
          *error = "unable to resolve configuration source path";
        return PLAINROOT_CORE_FS_IO_ERROR;
      }
      absolute = absolute.lexically_normal();
      auto parent_path = absolute.parent_path();
      auto name = absolute.filename().native();
      while (!parent_path.empty()) {
        ec.clear();
        if (std::filesystem::is_directory(parent_path, ec) && !ec) break;
        name = parent_path.filename().native();
        const auto next_parent = parent_path.parent_path();
        if (next_parent == parent_path) {
          parent_path.clear();
          break;
        }
        parent_path = next_parent;
      }
      const auto parent = parent_path.native();
      if (parent.empty() || name.empty()) {
        if (error != nullptr) *error = "invalid configuration source path";
        return PLAINROOT_CORE_FS_INVALID_ARGUMENT;
      }
      (*grouped_paths)[parent].insert(name);
    }
    return PLAINROOT_CORE_FS_OK;
  }

  plainroot_core_fs_result_v1 add_paths(
      const std::vector<std::filesystem::path>& paths, std::string* error) {
    std::map<std::string, std::set<std::string, std::less<>>> grouped_paths;
    const auto group_result = group_paths(paths, &grouped_paths, error);
    if (group_result != PLAINROOT_CORE_FS_OK) return group_result;
    for (const auto& [directory_path, names] : grouped_paths) {
      const auto existing =
          std::find_if(directories.begin(), directories.end(),
                       [&](const WatchedDirectory& directory) {
                         return directory.path == directory_path;
                       });
      if (existing != directories.end()) {
        existing->names.insert(names.begin(), names.end());
        continue;
      }

      auto watcher = std::make_unique<Watcher>();
      int32_t native_error = 0;
      const auto watch_result =
          Watcher::watch_directory(directory_path, *watcher, &native_error);
      if (watch_result != PLAINROOT_CORE_FS_OK) {
        if (error != nullptr)
          *error = "unable to watch configuration source directory " +
                   directory_path + " (OS error " +
                   std::to_string(native_error) + ")";
        return watch_result;
      }

      epoll_event event{};
      event.events = EPOLLIN;
      event.data.u32 = static_cast<uint32_t>(directories.size());
      if (epoll_ctl(notification_fd, EPOLL_CTL_ADD, watcher->notification_fd(),
                    &event) != 0) {
        if (error != nullptr)
          *error = "unable to monitor configuration source directory " +
                   directory_path + " (OS error " + std::to_string(errno) + ")";
        return PLAINROOT_CORE_FS_IO_ERROR;
      }
      directories.push_back({directory_path, names, std::move(watcher)});
    }
    return PLAINROOT_CORE_FS_OK;
  }

  plainroot_core_fs_result_v1 retain_paths(
      const std::vector<std::filesystem::path>& paths, std::string* error) {
    std::map<std::string, std::set<std::string, std::less<>>> desired_paths;
    const auto group_result = group_paths(paths, &desired_paths, error);
    if (group_result != PLAINROOT_CORE_FS_OK) return group_result;
    for (auto directory = directories.begin();
         directory != directories.end();) {
      const auto desired = desired_paths.find(directory->path);
      if (desired == desired_paths.end()) {
        directory = directories.erase(directory);
        continue;
      }
      directory->names.swap(desired->second);
      ++directory;
    }
    return PLAINROOT_CORE_FS_OK;
  }

  plainroot_core_fs_result_v1 dispatch(size_t maximum_events,
                                       size_t* events_dispatched, bool* changed,
                                       bool* unavailable) {
    if (events_dispatched != nullptr) *events_dispatched = 0;
    if (changed != nullptr) *changed = false;
    if (unavailable != nullptr) *unavailable = false;
    std::array<epoll_event, PLAINROOT_CORE_FS_WATCH_MAX_ACTIVE> ready_events{};
    int ready_count = 0;
    do {
      ready_count = epoll_wait(notification_fd, ready_events.data(),
                               static_cast<int>(ready_events.size()), 0);
    } while (ready_count < 0 && errno == EINTR);
    if (ready_count < 0) return PLAINROOT_CORE_FS_IO_ERROR;

    const size_t event_limit = maximum_events == 0
                                   ? PLAINROOT_CORE_FS_WATCH_DEFAULT_MAX_EVENTS
                                   : maximum_events;
    size_t total = 0;
    for (auto directory_it = directories.begin();
         directory_it != directories.end();) {
      if (total >= event_limit) break;
      size_t dispatched = 0;
      bool directory_unavailable = false;
      auto& directory = *directory_it;
      const auto result = directory.watcher->dispatch(
          [&](const plainroot::core::filesystem::WatchEvent& event) {
            if (event.kind == PLAINROOT_CORE_FS_WATCH_ROOT_UNAVAILABLE) {
              directory_unavailable = true;
              if (unavailable != nullptr) *unavailable = true;
              if (changed != nullptr) *changed = true;
            } else if (event.kind == PLAINROOT_CORE_FS_WATCH_RESCAN_REQUIRED ||
                       directory.names.contains(event.name)) {
              if (changed != nullptr) *changed = true;
            }
          },
          event_limit - total, &dispatched);
      total += dispatched;
      if (result != PLAINROOT_CORE_FS_OK) {
        if (events_dispatched != nullptr) *events_dispatched = total;
        return result;
      }
      if (directory_unavailable) {
        directory_it = directories.erase(directory_it);
      } else {
        ++directory_it;
      }
    }
    if (events_dispatched != nullptr) *events_dispatched = total;
    return PLAINROOT_CORE_FS_OK;
  }

  int notification_fd = -1;
  std::vector<WatchedDirectory> directories;
};

WatchSet::WatchSet(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

WatchSet::~WatchSet() = default;

plainroot_core_fs_result_v1 WatchSet::create(
    const std::vector<std::filesystem::path>& paths,
    std::unique_ptr<WatchSet>* output, std::string* error) {
  if (output == nullptr) return PLAINROOT_CORE_FS_INVALID_ARGUMENT;
  auto impl = std::make_unique<Impl>();
  impl->notification_fd = epoll_create1(EPOLL_CLOEXEC);
  if (impl->notification_fd < 0) {
    if (error != nullptr)
      *error = "unable to create configuration watch multiplexer (OS error " +
               std::to_string(errno) + ")";
    return PLAINROOT_CORE_FS_IO_ERROR;
  }
  auto candidate = std::unique_ptr<WatchSet>(new WatchSet(std::move(impl)));
  const auto result = candidate->add_paths(paths, error);
  if (result != PLAINROOT_CORE_FS_OK) return result;
  *output = std::move(candidate);
  return PLAINROOT_CORE_FS_OK;
}

plainroot_core_fs_result_v1 WatchSet::add_paths(
    const std::vector<std::filesystem::path>& paths, std::string* error) {
  return impl_->add_paths(paths, error);
}

plainroot_core_fs_result_v1 WatchSet::retain_paths(
    const std::vector<std::filesystem::path>& paths, std::string* error) {
  return impl_->retain_paths(paths, error);
}

int WatchSet::notification_fd() const noexcept {
  return impl_->notification_fd;
}

plainroot_core_fs_result_v1 WatchSet::dispatch(size_t maximum_events,
                                               size_t* events_dispatched,
                                               bool* changed,
                                               bool* unavailable) {
  return impl_->dispatch(maximum_events, events_dispatched, changed,
                         unavailable);
}

}  // namespace plainroot::config::detail
