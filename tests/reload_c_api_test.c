#define _GNU_SOURCE
#include <plainroot/config/config.h>

#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const plainroot_config_schema_node_v1 value_schema = {
    sizeof(plainroot_config_schema_node_v1), "value",
    PLAINROOT_CONFIG_VALUE_INTEGER, PLAINROOT_CONFIG_SCHEMA_REQUIRED,
    0.0, 0.0, 0, 0, NULL, 0, NULL};
static const plainroot_config_schema_node_v1 root_schema = {
    sizeof(plainroot_config_schema_node_v1), NULL,
    PLAINROOT_CONFIG_VALUE_OBJECT, 0,
    0.0, 0.0, 0, 0, &value_schema, 1, NULL};

static plainroot_config_result_v1 validate_document(
    const plainroot_config_document *document, void *user_data,
    char *error_buffer, size_t error_buffer_size) {
  const plainroot_config_schema_node_v1 *schema = user_data;
  plainroot_config_diagnostics *diagnostics = NULL;
  const plainroot_config_result_v1 result =
      plainroot_config_document_validate_v1(document, schema, &diagnostics);
  if (result != PLAINROOT_CONFIG_RESULT_OK) return result;
  const size_t count = plainroot_config_diagnostics_count(diagnostics);
  if (count != 0 && error_buffer != NULL && error_buffer_size != 0) {
    const char *path = NULL;
    const char *message = NULL;
    if (plainroot_config_diagnostics_get(diagnostics, 0, &path, &message) ==
        PLAINROOT_CONFIG_RESULT_OK)
      snprintf(error_buffer, error_buffer_size, "%s: %s", path, message);
  }
  plainroot_config_diagnostics_destroy(diagnostics);
  return count == 0 ? PLAINROOT_CONFIG_RESULT_OK
                    : PLAINROOT_CONFIG_RESULT_VALIDATION_ERROR;
}

static int write_config(const char *path, const char *text) {
  FILE *file = fopen(path, "wb");
  if (file == NULL) return 0;
  const size_t size = strlen(text);
  const int wrote_all = fwrite(text, 1, size, file) == size;
  const int close_result = fclose(file);
  return wrote_all && close_result == 0;
}

static int current_integer(
    const plainroot_config_reloadable_document *reloadable, int64_t *output) {
  const plainroot_config_document *document =
      plainroot_config_reloadable_document_current_v1(reloadable);
  const plainroot_config_value *value = NULL;
  if (document == NULL ||
      plainroot_config_object_get(
          plainroot_config_document_root(document), "value", &value) !=
          PLAINROOT_CONFIG_RESULT_OK)
    return 0;
  return plainroot_config_value_integer(value, output) ==
         PLAINROOT_CONFIG_RESULT_OK;
}

static int test_integer_bounds(void) {
  static const struct {
    int64_t value;
    double minimum;
    double maximum;
    size_t issues;
  } cases[] = {
    {INT64_C(9007199254740993), 0.0, 0x1p53, 1},
    {-INT64_C(9007199254740993), -0x1p53, 0.0, 1},
    {INT64_C(9007199254740992), 0x1p53, 0x1p53, 0},
    {INT64_MIN, -0x1p63, -0x1p63, 0},
    {INT64_MAX, 0x1p63, 0x1p64, 1},
    {-1, -0.5, 0.0, 1},
    {1, 0.0, 0.5, 1},
    {0, -0.5, 0.5, 0},
  };
  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    plainroot_config_schema_node_v1 schema = value_schema;
    schema.flags = PLAINROOT_CONFIG_SCHEMA_HAS_MINIMUM |
                   PLAINROOT_CONFIG_SCHEMA_HAS_MAXIMUM;
    schema.minimum = cases[i].minimum;
    schema.maximum = cases[i].maximum;
    plainroot_config_value *value =
        plainroot_config_value_create_integer(cases[i].value);
    plainroot_config_diagnostics *diagnostics = NULL;
    const int passed =
        plainroot_config_value_validate_v1(value, &schema, &diagnostics) ==
        PLAINROOT_CONFIG_RESULT_OK &&
        plainroot_config_diagnostics_count(diagnostics) == cases[i].issues;
    plainroot_config_diagnostics_destroy(diagnostics);
    plainroot_config_value_destroy(value);
    if (!passed) return 0;
  }
  return 1;
}

int main(void) {
  if (!test_integer_bounds()) return 14;
  char root[] = "/tmp/plainroot-config-c-reload-XXXXXX";
  if (mkdtemp(root) == NULL) return 1;
  char path[4096];
  if (snprintf(path, sizeof(path), "%s/settings.lua", root) >=
      (int)sizeof(path))
    return 2;
  if (!write_config(path, "return { value = 1 }\n")) return 3;

  plainroot_config_reloadable_document *reloadable = NULL;
  char error[256] = {0};
  if (plainroot_config_reloadable_document_create_v1(
          path, NULL, 80, validate_document, (void *)&root_schema,
          &reloadable, error, sizeof(error)) != PLAINROOT_CONFIG_RESULT_OK ||
      reloadable == NULL)
    return 4;
  if (plainroot_config_reloadable_document_generation_v1(reloadable) != 1 ||
      plainroot_config_reloadable_document_notification_fd_v1(reloadable) < 0)
    return 5;
  int64_t value = 0;
  if (!current_integer(reloadable, &value) || value != 1) return 6;

  /* An unrelated hint may consume the first dispatch budget. */
  char sibling[4096];
  if (snprintf(sibling, sizeof(sibling), "%s/unrelated", root) >=
      (int)sizeof(sibling) || mkdir(sibling, 0700) != 0)
    return 13;
  if (!write_config(path, "return {}\n")) return 7;
  struct pollfd descriptor = {
      plainroot_config_reloadable_document_notification_fd_v1(reloadable),
      POLLIN, 0};
  int validation_failed = 0;
  for (int attempt = 0; attempt < 8 && !validation_failed; ++attempt) {
    int timeout =
        plainroot_config_reloadable_document_next_timeout_ms_v1(reloadable);
    const int ready = poll(&descriptor, 1, timeout < 0 ? 250 : timeout);
    if (ready < 0 || (ready == 0 && timeout < 0)) return 8;
    uint8_t reloaded = 0;
    const plainroot_config_result_v1 result =
        plainroot_config_reloadable_document_dispatch_v1(
            reloadable, 1, NULL, &reloaded, error, sizeof(error));
    if (result == PLAINROOT_CONFIG_RESULT_VALIDATION_ERROR)
      validation_failed = 1;
    else if (result != PLAINROOT_CONFIG_RESULT_OK || reloaded)
      return 9;
  }
  if (!validation_failed ||
      plainroot_config_reloadable_document_generation_v1(reloadable) != 1 ||
      !current_integer(reloadable, &value) || value != 1 ||
      strcmp(error, "value: is required") != 0)
    return 10;

  if (plainroot_config_reloadable_document_destroy_v1(reloadable) !=
      PLAINROOT_CONFIG_RESULT_OK)
    return 11;
  if (unlink(path) != 0 || rmdir(sibling) != 0 || rmdir(root) != 0)
    return 12;
  return 0;
}
