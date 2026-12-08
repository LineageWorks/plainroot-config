/**
 * @file
 * @brief Lua configuration loading, typed values, diagnostics, and schema-aware reload.
 *
 * An owned document retains its typed value tree. A reloadable document
 * publishes only successfully loaded and validated candidates. Current
 * document and value views expire after a successful reload or destruction.
 * Dispatch on the thread that created the reloadable document.
 */

#ifndef PLAINROOT_CONFIG_CONFIG_H
#define PLAINROOT_CONFIG_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#if defined _WIN32 || defined __CYGWIN__
#  ifdef PLAINROOT_CONFIG_BUILD
#    define PLAINROOT_CONFIG_API __declspec(dllexport)
#  else
#    define PLAINROOT_CONFIG_API __declspec(dllimport)
#  endif
#elif defined __GNUC__
#  define PLAINROOT_CONFIG_API __attribute__((visibility("default")))
#else
#  define PLAINROOT_CONFIG_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define PLAINROOT_CONFIG_ABI_VERSION 1u
#define PLAINROOT_CONFIG_RELOAD_DEFAULT_DEBOUNCE_MS 150u

typedef struct plainroot_config_document plainroot_config_document;
typedef struct plainroot_config_value plainroot_config_value;
typedef struct plainroot_config_diagnostics plainroot_config_diagnostics;
struct plainroot_core_fs_root;
typedef struct plainroot_config_reloadable_document
    plainroot_config_reloadable_document;

typedef enum plainroot_config_result_v1 {
  PLAINROOT_CONFIG_RESULT_OK = 0,
  PLAINROOT_CONFIG_RESULT_INVALID_ARGUMENT = 1,
  PLAINROOT_CONFIG_RESULT_IO_ERROR = 2,
  PLAINROOT_CONFIG_RESULT_PARSE_ERROR = 3,
  PLAINROOT_CONFIG_RESULT_INVALID_VALUE = 4,
  PLAINROOT_CONFIG_RESULT_VALIDATION_ERROR = 5,
  PLAINROOT_CONFIG_RESULT_LIMIT_EXCEEDED = 6,
  PLAINROOT_CONFIG_RESULT_OUT_OF_MEMORY = 7,
  PLAINROOT_CONFIG_RESULT_INTERNAL_ERROR = 8,
  PLAINROOT_CONFIG_RESULT_WRONG_THREAD = 9,
  PLAINROOT_CONFIG_RESULT_BUSY = 10,
} plainroot_config_result_v1;

typedef enum plainroot_config_value_type_v1 {
  PLAINROOT_CONFIG_VALUE_EMPTY_TABLE = 0,
  PLAINROOT_CONFIG_VALUE_BOOLEAN = 1,
  PLAINROOT_CONFIG_VALUE_INTEGER = 2,
  PLAINROOT_CONFIG_VALUE_NUMBER = 3,
  PLAINROOT_CONFIG_VALUE_STRING = 4,
  PLAINROOT_CONFIG_VALUE_ARRAY = 5,
  PLAINROOT_CONFIG_VALUE_OBJECT = 6,
} plainroot_config_value_type_v1;

typedef struct plainroot_config_load_options_v1 {
  uint32_t struct_size;
  const char *const *include_roots;
  size_t include_root_count;
  /** Zero fields select the documented defaults. max_memory_bytes limits the
   * Lua VM and aggregate source bytes; max_source_bytes limits each file. */
  size_t max_memory_bytes;
  uint64_t max_instructions;
  size_t max_source_bytes;
  uint32_t max_include_depth;
} plainroot_config_load_options_v1;

/** Called on the reload object's creating thread for the initial document and
 * each parsed replacement. The document is borrowed for the callback. Return
 * OK to accept it; any other result rejects the candidate and keeps the last
 * accepted document active. Write a diagnostic into error_buffer when useful. */
typedef plainroot_config_result_v1 (*plainroot_config_reload_validator_v1)(
    const plainroot_config_document *document, void *user_data,
    char *error_buffer, size_t error_buffer_size);

typedef enum plainroot_config_schema_flags_v1 {
  PLAINROOT_CONFIG_SCHEMA_REQUIRED = 1u << 0,
  PLAINROOT_CONFIG_SCHEMA_ALLOW_UNKNOWN_KEYS = 1u << 1,
  PLAINROOT_CONFIG_SCHEMA_HAS_MINIMUM = 1u << 2,
  PLAINROOT_CONFIG_SCHEMA_HAS_MAXIMUM = 1u << 3,
  PLAINROOT_CONFIG_SCHEMA_HAS_MIN_COUNT = 1u << 4,
  PLAINROOT_CONFIG_SCHEMA_HAS_MAX_COUNT = 1u << 5,
} plainroot_config_schema_flags_v1;

/** Object members are named schema nodes. For arrays, `element` describes
 * each item. Numeric bounds apply to integers and numbers; count bounds apply
 * to UTF-8 byte lengths, array lengths, and object member counts. */
typedef struct plainroot_config_schema_node_v1 {
  uint32_t struct_size;
  const char *name;
  plainroot_config_value_type_v1 type;
  uint32_t flags;
  double minimum;
  double maximum;
  uint64_t minimum_count;
  uint64_t maximum_count;
  const struct plainroot_config_schema_node_v1 *members;
  size_t member_count;
  const struct plainroot_config_schema_node_v1 *element;
} plainroot_config_schema_node_v1;

PLAINROOT_CONFIG_API uint32_t plainroot_config_abi_version(void);

/** Executes UTF-8 Lua source in a constrained environment. The returned
 * value must be a table. Standard I/O, OS, debug, package, and coroutine
 * libraries are not exposed. `include(path)` loads another Lua source file
 * beneath the source directory or one of the explicitly allowed roots.
 * Returned values and all included files are owned by the document. */
PLAINROOT_CONFIG_API plainroot_config_result_v1
plainroot_config_document_load_lua_v1(
    const char *path, const plainroot_config_load_options_v1 *options,
    plainroot_config_document **document, char *error_buffer,
    size_t error_buffer_size);

/** Load with a borrowed Core directory grant. The source path and include
 * arguments must be relative. Includes are resolved relative to the
 * including file's name within that grant. include_root_count must be zero.
 * The grant is used for every source read and remains caller-owned. The
 * document owns the resulting values and reports a root-relative source
 * name. */
PLAINROOT_CONFIG_API plainroot_config_result_v1
plainroot_config_document_load_lua_at_v1(
    const struct plainroot_core_fs_root *root, const char *relative_path,
    const plainroot_config_load_options_v1 *options,
    plainroot_config_document **document, char *error_buffer,
    size_t error_buffer_size);

/** A reloadable document owns watchers for the root Lua file and every loaded
 * include() source, plus a last-known-good document.
 * A zero debounce interval selects 150 ms; values above 60,000 ms are invalid.
 * Load options are copied at creation. The validator and user_data must remain
 * valid until destroy. */
PLAINROOT_CONFIG_API plainroot_config_result_v1
plainroot_config_reloadable_document_create_v1(
    const char *path, const plainroot_config_load_options_v1 *load_options,
    uint32_t debounce_milliseconds,
    plainroot_config_reload_validator_v1 validator, void *user_data,
    plainroot_config_reloadable_document **output, char *error_buffer,
    size_t error_buffer_size);
/** Borrowed pollable fd; dispatch consumes it. It must not be read or closed. */
PLAINROOT_CONFIG_API int
plainroot_config_reloadable_document_notification_fd_v1(
    const plainroot_config_reloadable_document *reloadable);
/** Returns -1 when no reload is pending; otherwise milliseconds until the
 * debounce expires, rounded up. Call dispatch after that timeout. */
PLAINROOT_CONFIG_API int32_t
plainroot_config_reloadable_document_next_timeout_ms_v1(
    const plainroot_config_reloadable_document *reloadable);
/** Dispatches watcher hints and, when the debounce expires, loads and validates
 * one replacement. `events_dispatched` may be null. On failure, the current
 * document and generation are kept. `reloaded` is set only after a successful
 * transactional replacement. */
PLAINROOT_CONFIG_API plainroot_config_result_v1
plainroot_config_reloadable_document_dispatch_v1(
    plainroot_config_reloadable_document *reloadable, size_t maximum_events,
    size_t *events_dispatched, uint8_t *reloaded, char *error_buffer,
    size_t error_buffer_size);
/** Borrowed until a successful reload or destroy. Its values and strings share
 * the same lifetime. */
PLAINROOT_CONFIG_API const plainroot_config_document *
plainroot_config_reloadable_document_current_v1(
    const plainroot_config_reloadable_document *reloadable);
PLAINROOT_CONFIG_API uint64_t
plainroot_config_reloadable_document_generation_v1(
    const plainroot_config_reloadable_document *reloadable);
PLAINROOT_CONFIG_API plainroot_config_result_v1
plainroot_config_reloadable_document_destroy_v1(
    plainroot_config_reloadable_document *reloadable);
PLAINROOT_CONFIG_API void plainroot_config_document_destroy(
    plainroot_config_document *document);
PLAINROOT_CONFIG_API const char *plainroot_config_document_source_path(
    const plainroot_config_document *document);
PLAINROOT_CONFIG_API const plainroot_config_value *
plainroot_config_document_root(const plainroot_config_document *document);

PLAINROOT_CONFIG_API plainroot_config_value_type_v1 plainroot_config_value_type(
    const plainroot_config_value *value);
/** Builders allow data-only decoders and applications to construct the same
 * typed tree used by Lua documents. Container append/set calls take ownership
 * of `element` only on success. */
PLAINROOT_CONFIG_API plainroot_config_value *plainroot_config_value_create_array(void);
PLAINROOT_CONFIG_API plainroot_config_value *plainroot_config_value_create_object(void);
PLAINROOT_CONFIG_API plainroot_config_value *plainroot_config_value_create_boolean(uint8_t value);
PLAINROOT_CONFIG_API plainroot_config_value *plainroot_config_value_create_integer(int64_t value);
PLAINROOT_CONFIG_API plainroot_config_value *plainroot_config_value_create_number(double value);
PLAINROOT_CONFIG_API plainroot_config_value *plainroot_config_value_create_string(
    const char *utf8, size_t length);
PLAINROOT_CONFIG_API void plainroot_config_value_destroy(plainroot_config_value *value);
PLAINROOT_CONFIG_API plainroot_config_result_v1 plainroot_config_array_append(
    plainroot_config_value *array, plainroot_config_value *element);
PLAINROOT_CONFIG_API plainroot_config_result_v1 plainroot_config_object_set(
    plainroot_config_value *object, const char *key, size_t key_length,
    plainroot_config_value *member);
PLAINROOT_CONFIG_API size_t plainroot_config_value_size(
    const plainroot_config_value *value);
PLAINROOT_CONFIG_API plainroot_config_result_v1 plainroot_config_value_boolean(
    const plainroot_config_value *value, uint8_t *result);
PLAINROOT_CONFIG_API plainroot_config_result_v1 plainroot_config_value_integer(
    const plainroot_config_value *value, int64_t *result);
PLAINROOT_CONFIG_API plainroot_config_result_v1 plainroot_config_value_number(
    const plainroot_config_value *value, double *result);
/** Strings and object keys are borrowed until the document or value containing
 * them is destroyed. Explicit lengths permit embedded NUL bytes. */
PLAINROOT_CONFIG_API plainroot_config_result_v1 plainroot_config_value_string(
    const plainroot_config_value *value, const char **utf8, size_t *length);
PLAINROOT_CONFIG_API plainroot_config_result_v1 plainroot_config_array_at(
    const plainroot_config_value *value, size_t index,
    const plainroot_config_value **element);
PLAINROOT_CONFIG_API plainroot_config_result_v1 plainroot_config_object_entry(
    const plainroot_config_value *value, size_t index, const char **key,
    size_t *key_length, const plainroot_config_value **member);
PLAINROOT_CONFIG_API plainroot_config_result_v1 plainroot_config_object_get(
    const plainroot_config_value *value, const char *key,
    const plainroot_config_value **member);

PLAINROOT_CONFIG_API plainroot_config_result_v1
plainroot_config_value_validate_v1(
    const plainroot_config_value *value,
    const plainroot_config_schema_node_v1 *schema,
    plainroot_config_diagnostics **diagnostics);
PLAINROOT_CONFIG_API plainroot_config_result_v1
plainroot_config_document_validate_v1(
    const plainroot_config_document *document,
    const plainroot_config_schema_node_v1 *schema,
    plainroot_config_diagnostics **diagnostics);
PLAINROOT_CONFIG_API size_t plainroot_config_diagnostics_count(
    const plainroot_config_diagnostics *diagnostics);
PLAINROOT_CONFIG_API plainroot_config_result_v1 plainroot_config_diagnostics_get(
    const plainroot_config_diagnostics *diagnostics, size_t index,
    const char **path, const char **message);
PLAINROOT_CONFIG_API void plainroot_config_diagnostics_destroy(
    plainroot_config_diagnostics *diagnostics);

#ifdef __cplusplus
}
#endif

#endif
