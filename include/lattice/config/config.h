#ifndef LATTICE_CONFIG_CONFIG_H
#define LATTICE_CONFIG_CONFIG_H

#include <stddef.h>
#include <stdint.h>

#if defined _WIN32 || defined __CYGWIN__
#  ifdef LATTICE_CONFIG_BUILD
#    define LATTICE_CONFIG_API __declspec(dllexport)
#  else
#    define LATTICE_CONFIG_API __declspec(dllimport)
#  endif
#elif defined __GNUC__
#  define LATTICE_CONFIG_API __attribute__((visibility("default")))
#else
#  define LATTICE_CONFIG_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define LATTICE_CONFIG_ABI_VERSION 1u

typedef struct lattice_config_document lattice_config_document;
typedef struct lattice_config_value lattice_config_value;
typedef struct lattice_config_diagnostics lattice_config_diagnostics;

typedef enum lattice_config_result_v1 {
  LATTICE_CONFIG_RESULT_OK = 0,
  LATTICE_CONFIG_RESULT_INVALID_ARGUMENT = 1,
  LATTICE_CONFIG_RESULT_IO_ERROR = 2,
  LATTICE_CONFIG_RESULT_PARSE_ERROR = 3,
  LATTICE_CONFIG_RESULT_INVALID_VALUE = 4,
  LATTICE_CONFIG_RESULT_VALIDATION_ERROR = 5,
  LATTICE_CONFIG_RESULT_LIMIT_EXCEEDED = 6,
  LATTICE_CONFIG_RESULT_OUT_OF_MEMORY = 7,
  LATTICE_CONFIG_RESULT_INTERNAL_ERROR = 8,
} lattice_config_result_v1;

typedef enum lattice_config_value_type_v1 {
  LATTICE_CONFIG_VALUE_EMPTY_TABLE = 0,
  LATTICE_CONFIG_VALUE_BOOLEAN = 1,
  LATTICE_CONFIG_VALUE_INTEGER = 2,
  LATTICE_CONFIG_VALUE_NUMBER = 3,
  LATTICE_CONFIG_VALUE_STRING = 4,
  LATTICE_CONFIG_VALUE_ARRAY = 5,
  LATTICE_CONFIG_VALUE_OBJECT = 6,
} lattice_config_value_type_v1;

typedef struct lattice_config_load_options_v1 {
  uint32_t struct_size;
  const char *const *include_roots;
  size_t include_root_count;
  /* Zero fields select the documented defaults. max_memory_bytes limits the
   * Lua VM and aggregate source bytes; max_source_bytes limits each file. */
  size_t max_memory_bytes;
  uint64_t max_instructions;
  size_t max_source_bytes;
  uint32_t max_include_depth;
} lattice_config_load_options_v1;

typedef enum lattice_config_schema_flags_v1 {
  LATTICE_CONFIG_SCHEMA_REQUIRED = 1u << 0,
  LATTICE_CONFIG_SCHEMA_ALLOW_UNKNOWN_KEYS = 1u << 1,
  LATTICE_CONFIG_SCHEMA_HAS_MINIMUM = 1u << 2,
  LATTICE_CONFIG_SCHEMA_HAS_MAXIMUM = 1u << 3,
  LATTICE_CONFIG_SCHEMA_HAS_MIN_COUNT = 1u << 4,
  LATTICE_CONFIG_SCHEMA_HAS_MAX_COUNT = 1u << 5,
} lattice_config_schema_flags_v1;

/* Object members are named schema nodes. For arrays, `element` describes
 * each item. Numeric bounds apply to integers and numbers; count bounds apply
 * to UTF-8 byte lengths, array lengths, and object member counts. */
typedef struct lattice_config_schema_node_v1 {
  uint32_t struct_size;
  const char *name;
  lattice_config_value_type_v1 type;
  uint32_t flags;
  double minimum;
  double maximum;
  uint64_t minimum_count;
  uint64_t maximum_count;
  const struct lattice_config_schema_node_v1 *members;
  size_t member_count;
  const struct lattice_config_schema_node_v1 *element;
} lattice_config_schema_node_v1;

LATTICE_CONFIG_API uint32_t lattice_config_abi_version(void);

/* Executes UTF-8 Lua 5.4 source in a constrained environment. The returned
 * value must be a table. Standard I/O, OS, debug, package, and coroutine
 * libraries are not exposed. `include(path)` loads another Lua source file
 * beneath the source directory or one of the explicitly allowed roots.
 * Returned values and all included files are owned by the document. */
LATTICE_CONFIG_API lattice_config_result_v1
lattice_config_document_load_lua_v1(
    const char *path, const lattice_config_load_options_v1 *options,
    lattice_config_document **document, char *error_buffer,
    size_t error_buffer_size);
LATTICE_CONFIG_API void lattice_config_document_destroy(
    lattice_config_document *document);
LATTICE_CONFIG_API const char *lattice_config_document_source_path(
    const lattice_config_document *document);
LATTICE_CONFIG_API const lattice_config_value *
lattice_config_document_root(const lattice_config_document *document);

LATTICE_CONFIG_API lattice_config_value_type_v1 lattice_config_value_type(
    const lattice_config_value *value);
/* Builders allow data-only decoders and applications to construct the same
 * typed tree used by Lua documents. Container append/set calls take ownership
 * of `element` only on success. */
LATTICE_CONFIG_API lattice_config_value *lattice_config_value_create_array(void);
LATTICE_CONFIG_API lattice_config_value *lattice_config_value_create_object(void);
LATTICE_CONFIG_API lattice_config_value *lattice_config_value_create_boolean(uint8_t value);
LATTICE_CONFIG_API lattice_config_value *lattice_config_value_create_integer(int64_t value);
LATTICE_CONFIG_API lattice_config_value *lattice_config_value_create_number(double value);
LATTICE_CONFIG_API lattice_config_value *lattice_config_value_create_string(
    const char *utf8, size_t length);
LATTICE_CONFIG_API void lattice_config_value_destroy(lattice_config_value *value);
LATTICE_CONFIG_API lattice_config_result_v1 lattice_config_array_append(
    lattice_config_value *array, lattice_config_value *element);
LATTICE_CONFIG_API lattice_config_result_v1 lattice_config_object_set(
    lattice_config_value *object, const char *key, size_t key_length,
    lattice_config_value *member);
LATTICE_CONFIG_API size_t lattice_config_value_size(
    const lattice_config_value *value);
LATTICE_CONFIG_API lattice_config_result_v1 lattice_config_value_boolean(
    const lattice_config_value *value, uint8_t *result);
LATTICE_CONFIG_API lattice_config_result_v1 lattice_config_value_integer(
    const lattice_config_value *value, int64_t *result);
LATTICE_CONFIG_API lattice_config_result_v1 lattice_config_value_number(
    const lattice_config_value *value, double *result);
/* Strings and object keys are borrowed until the document or value containing
 * them is destroyed. Explicit lengths permit embedded NUL bytes. */
LATTICE_CONFIG_API lattice_config_result_v1 lattice_config_value_string(
    const lattice_config_value *value, const char **utf8, size_t *length);
LATTICE_CONFIG_API lattice_config_result_v1 lattice_config_array_at(
    const lattice_config_value *value, size_t index,
    const lattice_config_value **element);
LATTICE_CONFIG_API lattice_config_result_v1 lattice_config_object_entry(
    const lattice_config_value *value, size_t index, const char **key,
    size_t *key_length, const lattice_config_value **member);
LATTICE_CONFIG_API lattice_config_result_v1 lattice_config_object_get(
    const lattice_config_value *value, const char *key,
    const lattice_config_value **member);

LATTICE_CONFIG_API lattice_config_result_v1
lattice_config_value_validate_v1(
    const lattice_config_value *value,
    const lattice_config_schema_node_v1 *schema,
    lattice_config_diagnostics **diagnostics);
LATTICE_CONFIG_API lattice_config_result_v1
lattice_config_document_validate_v1(
    const lattice_config_document *document,
    const lattice_config_schema_node_v1 *schema,
    lattice_config_diagnostics **diagnostics);
LATTICE_CONFIG_API size_t lattice_config_diagnostics_count(
    const lattice_config_diagnostics *diagnostics);
LATTICE_CONFIG_API lattice_config_result_v1 lattice_config_diagnostics_get(
    const lattice_config_diagnostics *diagnostics, size_t index,
    const char **path, const char **message);
LATTICE_CONFIG_API void lattice_config_diagnostics_destroy(
    lattice_config_diagnostics *diagnostics);

#ifdef __cplusplus
}
#endif

#endif
