#include <plainroot/config/config.hpp>
#include <plainroot/core/filesystem.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using plainroot::config::Document;
using plainroot::core::filesystem::DirectoryRoot;

struct Fixture {
  fs::path path;
  ~Fixture() {
    std::error_code ignored;
    fs::remove_all(path, ignored);
  }
};

void check(bool condition, const char *message) {
  if (!condition) throw std::runtime_error(message);
}
}  // namespace

int main() {
  try {
    char pattern[] = "/tmp/plainroot-config-directory-XXXXXX";
    check(::mkdtemp(pattern) != nullptr, "create a private fixture");
    const Fixture fixture{pattern};
    const auto bundle = fixture.path / "bundle";
    fs::create_directories(bundle / "views");
    std::ofstream(bundle / "application.lua") << "return include('views/overview.lua')\n";
    std::ofstream(bundle / "views/overview.lua") << "return include('../shared.lua')\n";
    std::ofstream(bundle / "shared.lua") << "return { title = 'granted bundle' }\n";
    std::ofstream(fixture.path / "other.lua") << "return { title = 'separate fixture' }\n";
    fs::create_symlink("../other.lua", bundle / "outside.lua");
    std::ofstream(bundle / "outside_include.lua") << "return include('outside.lua')\n";
    std::ofstream(bundle / "cycle.lua") << "return include('cycle_alias.lua')\n";
    fs::create_symlink("cycle.lua", bundle / "cycle_alias.lua");
    std::ofstream(bundle / "absolute.lua") << "return include("
        << std::quoted((bundle / "shared.lua").native()) << ")\n";
    std::ofstream(bundle / "nul.lua")
        << "return include('shared.lua' .. string.char(0))\n";
    std::ofstream(bundle / "large_entry.lua") << "return include('large.lua')\n";
    std::ofstream(bundle / "large.lua") << "-- " << std::string(200, 'a') << "\nreturn {}\n";

    DirectoryRoot root;
    const auto opened = root.open(bundle.native());
    if (opened == PLAINROOT_CORE_FS_NOT_SUPPORTED) return 77;
    check(opened == PLAINROOT_CORE_FS_OK, "open the granted root");

    Document document;
    std::string error;
    check(Document::load_lua_at(root.c_handle(), "application.lua", &document, &error),
          "load nested includes beneath the granted directory");
    check(document.source_path() == "application.lua" &&
          document.root().get("title").string() == "granted bundle",
          "the document owns its values and relative source identity");
    check(!Document::load_lua_at(root.c_handle(), "outside_include.lua", &document, &error),
          "reject an outside link used by an include");
    check(!Document::load_lua_at(root.c_handle(), "absolute.lua", &document, &error),
          "reject an absolute include even when it names an in-root file");
    check(!Document::load_lua_at(root.c_handle(), "nul.lua", &document, &error),
          "reject a Lua include argument containing a NUL byte");
    check(!Document::load_lua_at(root.c_handle(), "cycle.lua", &document, &error) &&
          error.find("include cycle") != std::string::npos,
          "detect an include cycle through a relative symlink");
    plainroot_config_load_options_v1 options{};
    options.struct_size = sizeof(options);
    options.max_source_bytes = 64;
    check(!Document::load_lua_at(root.c_handle(), "large_entry.lua", &document, &error, &options) &&
          error.find("source size limit") != std::string::npos,
          "enforce the source cap on includes");
    check(document.root().get("title").string() == "granted bundle",
          "failed loads leave a published document intact");

    plainroot_config_document *invalid = nullptr;
    options.include_root_count = 1;
    check(plainroot_config_document_load_lua_at_v1(root.c_handle(), "application.lua",
              &options, &invalid, nullptr, 0) == PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT &&
          invalid == nullptr, "the directory grant cannot expand to additional roots");
    check(plainroot_config_document_load_lua_at_v1(nullptr, "application.lua",
              nullptr, &invalid, nullptr, 0) == PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT &&
          invalid == nullptr, "a missing grant must not fall back to regular loading");

    fs::rename(bundle, fixture.path / "moved");
    fs::create_directory(bundle);
    std::ofstream(bundle / "application.lua") << "return { title = 'replacement' }\n";
    check(Document::load_lua_at(root.c_handle(), "application.lua", &document, &error) &&
          document.root().get("title").string() == "granted bundle",
          "reload after pathname replacement uses the same grant for every include");
  } catch (const std::exception &error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
  }
}
