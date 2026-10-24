#pragma once

#include <plainroot/core/filesystem.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "internal.hpp"

namespace plainroot::config::detail {

class PLAINROOT_CONFIG_INTERNAL WatchSet final {
 public:
  ~WatchSet();

  WatchSet(const WatchSet&) = delete;
  WatchSet& operator=(const WatchSet&) = delete;

  static plainroot_core_fs_result_v1 create(
      const std::vector<std::filesystem::path>& paths,
      std::unique_ptr<WatchSet>* output, std::string* error);

  plainroot_core_fs_result_v1 add_paths(
      const std::vector<std::filesystem::path>& paths, std::string* error);
  plainroot_core_fs_result_v1 retain_paths(
      const std::vector<std::filesystem::path>& paths, std::string* error);
  int notification_fd() const noexcept;
  plainroot_core_fs_result_v1 dispatch(size_t maximum_events,
                                       size_t* events_dispatched, bool* changed,
                                       bool* unavailable);

 private:
  struct Impl;

  explicit WatchSet(std::unique_ptr<Impl> impl);

  std::unique_ptr<Impl> impl_;
};

}  // namespace plainroot::config::detail
