#include "internal.hpp"

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>

namespace {

constexpr size_t kDefaultMemory = 8U * 1024U * 1024U;
constexpr size_t kDefaultSource = 1024U * 1024U;
constexpr uint64_t kDefaultInstructions = 2U * 1000U * 1000U;
constexpr uint32_t kDefaultDepth = 24;
constexpr size_t kMaxNodes = 100000;

struct Runtime {
  size_t memory_limit = kDefaultMemory;
  size_t memory_used = 0;
  size_t aggregate_source_bytes = 0;
  size_t source_limit = kDefaultSource;
  uint64_t instruction_limit = kDefaultInstructions;
  uint64_t instruction_count = 0;
  uint32_t depth_limit = kDefaultDepth;
  int environment_ref = LUA_NOREF;
  std::vector<std::filesystem::path> roots;
  std::vector<std::filesystem::path> active;
  std::string error;
};

void *limited_alloc(void *userdata, void *pointer, size_t old_size, size_t new_size) {
  auto *runtime = static_cast<Runtime *>(userdata);
  if (new_size == 0) {
    if (pointer != nullptr) {
      runtime->memory_used -= std::min(runtime->memory_used, old_size);
      std::free(pointer);
    }
    return nullptr;
  }
  const size_t base = pointer == nullptr ? 0 : old_size;
  if (new_size > base && new_size - base > runtime->memory_limit -
      std::min(runtime->memory_used, runtime->memory_limit)) return nullptr;
  void *result = std::realloc(pointer, new_size);
  if (result != nullptr) {
    if (new_size >= base) runtime->memory_used += new_size - base;
    else runtime->memory_used -= std::min(runtime->memory_used, base - new_size);
  }
  return result;
}

void instruction_hook(lua_State *lua, lua_Debug *) {
  auto *runtime = static_cast<Runtime *>(lua_getextraspace(lua));
  runtime->instruction_count += 1000;
  if (runtime->instruction_count > runtime->instruction_limit) {
    runtime->error = "Lua instruction limit exceeded";
    luaL_error(lua, "%s", runtime->error.c_str());
  }
}

bool within(const std::filesystem::path &path, const std::filesystem::path &root) {
  auto p = path.begin();
  auto r = root.begin();
  for (; r != root.end(); ++r, ++p)
    if (p == path.end() || *p != *r) return false;
  return true;
}

bool resolve_allowed(Runtime *runtime, const char *requested,
                     std::filesystem::path *resolved) {
  if (requested == nullptr || requested[0] == '\0') {
    runtime->error = "include path must be a non-empty string";
    return false;
  }
  std::filesystem::path candidate(requested);
  if (candidate.is_relative() && !runtime->active.empty())
    candidate = runtime->active.back().parent_path() / candidate;
  std::error_code ec;
  auto canonical = std::filesystem::weakly_canonical(candidate, ec);
  if (ec) {
    runtime->error = "unable to resolve include path: " + candidate.string();
    return false;
  }
  for (const auto &root : runtime->roots) {
    if (within(canonical, root)) {
      *resolved = std::move(canonical);
      return true;
    }
  }
  runtime->error = "include path is outside configured roots: " + canonical.string();
  return false;
}

bool include_file(lua_State *lua, Runtime *runtime, const char *requested) {
  std::filesystem::path path;
  if (!resolve_allowed(runtime, requested, &path)) return false;
  if (runtime->active.size() >= runtime->depth_limit) {
    runtime->error = "configuration include depth limit exceeded";
    return false;
  }
  if (std::find(runtime->active.begin(), runtime->active.end(), path) != runtime->active.end()) {
    runtime->error = "configuration include cycle: " + path.string();
    return false;
  }
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  if (!input) { runtime->error = "cannot read configuration include: " + path.string(); return false; }
  const auto length = input.tellg();
  if (length < 0 || static_cast<uint64_t>(length) > runtime->source_limit) {
    runtime->error = "configuration source size limit exceeded: " + path.string();
    return false;
  }
  if (static_cast<size_t>(length) > runtime->memory_limit -
      std::min(runtime->aggregate_source_bytes, runtime->memory_limit)) {
    runtime->error = "aggregate configuration source limit exceeded";
    return false;
  }
  runtime->aggregate_source_bytes += static_cast<size_t>(length);
  std::string source(static_cast<size_t>(length), '\0');
  input.seekg(0);
  if (!source.empty() && !input.read(source.data(), static_cast<std::streamsize>(source.size()))) {
    runtime->error = "cannot read configuration include: " + path.string();
    return false;
  }
  runtime->active.push_back(path);
  const int load_result = luaL_loadbufferx(lua, source.data(), source.size(), path.c_str(), "t");
  if (load_result == LUA_OK) {
    lua_rawgeti(lua, LUA_REGISTRYINDEX, runtime->environment_ref);
    if (!lua_setupvalue(lua, -2, 1)) lua_pop(lua, 1);
    lua_sethook(lua, instruction_hook, LUA_MASKCOUNT, 1000);
    const int call_result = lua_pcall(lua, 0, 1, 0);
    lua_sethook(lua, instruction_hook, LUA_MASKCOUNT, 1000);
    runtime->active.pop_back();
    if (call_result != LUA_OK) {
      const char *error = lua_tostring(lua, -1);
      runtime->error = error == nullptr ? "included Lua source failed" : error;
      lua_pop(lua, 1);
      return false;
    }
    return true;
  }
  runtime->active.pop_back();
  const char *error = lua_tostring(lua, -1);
  runtime->error = error == nullptr ? "unable to parse included Lua source" : error;
  lua_pop(lua, 1);
  return false;
}

int lua_include(lua_State *lua) {
  auto *runtime = static_cast<Runtime *>(lua_getextraspace(lua));
  const char *requested = luaL_checkstring(lua, 1);
  if (include_file(lua, runtime, requested)) return 1;
  return luaL_error(lua, "%s", runtime->error.c_str());
}

void open_library(lua_State *lua, const char *name, lua_CFunction opener) {
  luaL_requiref(lua, name, opener, 1);
  lua_pop(lua, 1);
}

void open_safe_environment(lua_State *lua, Runtime *runtime) {
  open_library(lua, "_G", luaopen_base);
  open_library(lua, LUA_TABLIBNAME, luaopen_table);
  open_library(lua, LUA_STRLIBNAME, luaopen_string);
  open_library(lua, LUA_MATHLIBNAME, luaopen_math);
  open_library(lua, LUA_UTF8LIBNAME, luaopen_utf8);
  lua_getglobal(lua, "_G");
  for (const char *name : {"dofile", "loadfile", "load", "collectgarbage", "print"}) {
    lua_pushnil(lua);
    lua_setfield(lua, -2, name);
  }
  lua_getfield(lua, -1, "math");
  lua_pushnil(lua); lua_setfield(lua, -2, "random");
  lua_pushnil(lua); lua_setfield(lua, -2, "randomseed");
  lua_pop(lua, 1);
  lua_pushcfunction(lua, lua_include);
  lua_setfield(lua, -2, "include");
  lua_pushvalue(lua, -1);
  runtime->environment_ref = luaL_ref(lua, LUA_REGISTRYINDEX);
  lua_pop(lua, 1);
}

bool convert_value(lua_State *lua, int index, std::unique_ptr<plainroot_config_value> *out,
                   size_t *nodes, unsigned depth, std::string *error) {
  if (depth > 64 || ++*nodes > kMaxNodes) {
    *error = "configuration value limit exceeded";
    return false;
  }
  index = lua_absindex(lua, index);
  auto value = std::make_unique<plainroot_config_value>();
  switch (lua_type(lua, index)) {
    case LUA_TBOOLEAN:
      value->type = PLAINROOT_CONFIG_VALUE_BOOLEAN;
      value->boolean = lua_toboolean(lua, index) != 0;
      break;
    case LUA_TNUMBER:
      if (lua_isinteger(lua, index)) {
        value->type = PLAINROOT_CONFIG_VALUE_INTEGER;
        value->integer = static_cast<int64_t>(lua_tointeger(lua, index));
      } else {
        const double number = lua_tonumber(lua, index);
        if (!std::isfinite(number)) { *error = "configuration numbers must be finite"; return false; }
        value->type = PLAINROOT_CONFIG_VALUE_NUMBER;
        value->number = number;
      }
      break;
    case LUA_TSTRING: {
      value->type = PLAINROOT_CONFIG_VALUE_STRING;
      size_t length = 0;
      const char *text = lua_tolstring(lua, index, &length);
      value->string.assign(text, length);
      break;
    }
    case LUA_TTABLE: {
      bool has_integer = false, has_string = false;
      size_t count = 0, max_index = 0;
      lua_pushnil(lua);
      while (lua_next(lua, index) != 0) {
        ++count;
        if (lua_type(lua, -2) == LUA_TSTRING) has_string = true;
        else if (lua_isinteger(lua, -2)) {
          const lua_Integer key = lua_tointeger(lua, -2);
          if (key < 1 || static_cast<uint64_t>(key) > kMaxNodes) {
            lua_pop(lua, 2); *error = "array indices must be positive and bounded"; return false;
          }
          has_integer = true;
          max_index = std::max(max_index, static_cast<size_t>(key));
        } else { lua_pop(lua, 2); *error = "tables may only use string or positive integer keys"; return false; }
        lua_pop(lua, 1);
      }
      if (has_integer && has_string) { *error = "tables cannot mix array and object keys"; return false; }
      if (!has_integer && !has_string) value->type = PLAINROOT_CONFIG_VALUE_EMPTY_TABLE;
      else if (has_integer) {
        if (max_index != count) { *error = "arrays must be dense and contain no holes"; return false; }
        value->type = PLAINROOT_CONFIG_VALUE_ARRAY;
        value->array.reserve(count);
        for (size_t n = 1; n <= count; ++n) {
          lua_rawgeti(lua, index, static_cast<lua_Integer>(n));
          std::unique_ptr<plainroot_config_value> child;
          const bool ok = convert_value(lua, -1, &child, nodes, depth + 1, error);
          lua_pop(lua, 1);
          if (!ok) return false;
          value->array.push_back(std::move(child));
        }
      } else {
        value->type = PLAINROOT_CONFIG_VALUE_OBJECT;
        value->object.reserve(count);
        lua_pushnil(lua);
        while (lua_next(lua, index) != 0) {
          size_t key_length = 0;
          const char *key = lua_tolstring(lua, -2, &key_length);
          std::string name(key, key_length);
          std::unique_ptr<plainroot_config_value> child;
          const bool ok = convert_value(lua, -1, &child, nodes, depth + 1, error);
          lua_pop(lua, 1);
          if (!ok) { lua_pop(lua, 1); return false; }
          value->object.emplace_back(std::move(name), std::move(child));
        }
        std::sort(value->object.begin(), value->object.end(),
            [](const auto &a, const auto &b) { return a.first < b.first; });
      }
      break;
    }
    default:
      *error = "configuration values must contain only tables and scalar values";
      return false;
  }
  *out = std::move(value);
  return true;
}

void set_error(char *buffer, size_t size, const std::string &message) {
  if (buffer == nullptr || size == 0) return;
  const size_t count = std::min(size - 1, message.size());
  std::memcpy(buffer, message.data(), count);
  buffer[count] = '\0';
}

}  // namespace

extern "C" plainroot_config_result_v1 plainroot_config_document_load_lua_v1(
    const char *path, const plainroot_config_load_options_v1 *options,
    plainroot_config_document **document, char *error_buffer, size_t error_buffer_size) {
  if (document != nullptr) *document = nullptr;
  if (path == nullptr || document == nullptr) return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
  try {
  Runtime runtime;
  if (options != nullptr) {
    if (options->struct_size < sizeof(plainroot_config_load_options_v1))
      return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
    if (options->max_memory_bytes) runtime.memory_limit = options->max_memory_bytes;
    if (options->max_instructions) runtime.instruction_limit = options->max_instructions;
    if (options->max_source_bytes) runtime.source_limit = options->max_source_bytes;
    if (options->max_include_depth) runtime.depth_limit = options->max_include_depth;
  }
  std::error_code ec;
  const auto source_path = std::filesystem::weakly_canonical(path, ec);
  if (ec) { set_error(error_buffer, error_buffer_size, "unable to resolve configuration path"); return PLAINROOT_CONFIG_RESULT_IO_ERROR; }
  runtime.roots.push_back(source_path.parent_path());
  if (options != nullptr) {
    for (size_t i = 0; i < options->include_root_count; ++i) {
      if (options->include_roots == nullptr || options->include_roots[i] == nullptr)
        return PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT;
      auto root = std::filesystem::weakly_canonical(options->include_roots[i], ec);
      if (ec) { set_error(error_buffer, error_buffer_size, "unable to resolve include root"); return PLAINROOT_CONFIG_RESULT_IO_ERROR; }
      runtime.roots.push_back(std::move(root));
    }
  }
  std::ifstream file(source_path, std::ios::binary | std::ios::ate);
  if (!file) { set_error(error_buffer, error_buffer_size, "unable to open configuration file"); return PLAINROOT_CONFIG_RESULT_IO_ERROR; }
  const auto size = file.tellg();
  if (size < 0 || static_cast<uint64_t>(size) > runtime.source_limit) {
    set_error(error_buffer, error_buffer_size, "configuration source size limit exceeded");
    return PLAINROOT_CONFIG_RESULT_LIMIT_EXCEEDED;
  }
  if (static_cast<size_t>(size) > runtime.memory_limit) {
    set_error(error_buffer, error_buffer_size, "aggregate configuration source limit exceeded");
    return PLAINROOT_CONFIG_RESULT_LIMIT_EXCEEDED;
  }
  runtime.aggregate_source_bytes = static_cast<size_t>(size);
  std::string source(static_cast<size_t>(size), '\0');
  file.seekg(0);
  if (!source.empty() && !file.read(source.data(), static_cast<std::streamsize>(source.size()))) {
    set_error(error_buffer, error_buffer_size, "unable to read configuration file");
    return PLAINROOT_CONFIG_RESULT_IO_ERROR;
  }
  runtime.active.push_back(source_path);
  lua_State *lua = lua_newstate(limited_alloc, &runtime);
  if (lua == nullptr) { set_error(error_buffer, error_buffer_size, "unable to allocate Lua state"); return PLAINROOT_CONFIG_RESULT_LIMIT_EXCEEDED; }
  *static_cast<Runtime **>(lua_getextraspace(lua)) = &runtime;
  open_safe_environment(lua, &runtime);
  int status = luaL_loadbufferx(lua, source.data(), source.size(), source_path.c_str(), "t");
  if (status == LUA_OK) {
    lua_rawgeti(lua, LUA_REGISTRYINDEX, runtime.environment_ref);
    if (!lua_setupvalue(lua, -2, 1)) lua_pop(lua, 1);
    lua_sethook(lua, instruction_hook, LUA_MASKCOUNT, 1000);
    status = lua_pcall(lua, 0, 1, 0);
  }
  if (status != LUA_OK) {
    const char *message = lua_tostring(lua, -1);
    set_error(error_buffer, error_buffer_size,
        runtime.error.empty() ? (message == nullptr ? "Lua configuration failed" : message) : runtime.error);
    lua_close(lua);
    return status == LUA_ERRMEM ? PLAINROOT_CONFIG_RESULT_LIMIT_EXCEEDED : PLAINROOT_CONFIG_RESULT_PARSE_ERROR;
  }
  if (!lua_istable(lua, -1)) {
    set_error(error_buffer, error_buffer_size, "configuration must return a table");
    lua_close(lua);
    return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  }
  auto result = std::make_unique<plainroot_config_document>();
  result->source_path = source_path;
  size_t nodes = 0;
  std::string conversion_error;
  if (!convert_value(lua, -1, &result->root, &nodes, 0, &conversion_error)) {
    set_error(error_buffer, error_buffer_size, conversion_error);
    lua_close(lua);
    return PLAINROOT_CONFIG_RESULT_INVALID_VALUE;
  }
  lua_close(lua);
  *document = result.release();
  if (error_buffer != nullptr && error_buffer_size) error_buffer[0] = '\0';
  return PLAINROOT_CONFIG_RESULT_OK;
  } catch (const std::bad_alloc &) {
    set_error(error_buffer, error_buffer_size, "out of memory loading configuration");
    return PLAINROOT_CONFIG_RESULT_OUT_OF_MEMORY;
  } catch (const std::exception &exception) {
    set_error(error_buffer, error_buffer_size, exception.what());
    return PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR;
  } catch (...) {
    set_error(error_buffer, error_buffer_size, "unexpected configuration loader failure");
    return PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR;
  }
}
