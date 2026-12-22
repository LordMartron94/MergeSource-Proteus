#include <unistd.h>

#include <nexus.h>

#include "../proteus.h"
#include "../proteus_plugin_api.h"
#include "../src/p_internal.h"

static void p_seal_stderr_print(const char *message) {
  NexusError *error;

  error = nexus_stdio_stderr_write_formatted("%s\n", message);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return;
  }

  error = nexus_stdio_stderr_flush();

  /* Diagnostic output is best-effort. */
  (void)error;
}

static void p_seal_error_print(NexusError *error) {
  char buffer[2048];

  (void)nexus_program_errors_error_print(error, buffer, NEXUS_SIZEOF(buffer));

  buffer[NEXUS_SIZEOF(buffer) - 1U] = '\0';

  p_seal_stderr_print(buffer);
}

/*
Preserve the original error while reporting secondary
errors occurring during resource cleanup.
*/
static NexusError *p_seal_error_merge(NexusError *primary, NexusError *secondary) {
  if (secondary->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    return primary;
  }

  if (primary->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    return secondary;
  }

  p_seal_error_print(secondary);

  return primary;
}

static NexusError *p_seal_plugin(const NexusPath *path) {
  NexusError *error;

  NexusFileHandle *file = NULL;

  void      *mapped_data = NULL;
  uint_large mapped_size = 0;
  uint_large file_size;

  PDynamicLibraryPlatformData *platform_data = NULL;

  const void *metadata_data;
  uint_large  metadata_size;

  ProteusPluginMetadata metadata;

  byte   digest[NEXUS_HASH_SHA256_SIZE];
  byte   verification_digest[NEXUS_HASH_SHA256_SIZE];
  uint64 hash_offset;

  /* --- FILE OPENING --- */

  error = nexus_filesystem_file_open(path, NFM_READ_BINARY_PLUS, &file);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  error = nexus_filesystem_file_size_get(file, &file_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  if (file_size == 0) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Cannot seal an empty library.");

    goto cleanup;
  }

  /* --- FILE MAPPING --- */

  error = nexus_memory_map(file, file_size, NMP_READ_WRITE, NMS_SHARED, &mapped_data, &mapped_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  /* --- BINARY VALIDATION --- */

  error = p_dynamic_library_platform_initialize(path, (const byte *)mapped_data, file_size, NULL, &platform_data);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  /* --- METADATA INSPECTION --- */

  error = p_dynamic_library_platform_symbol_inspect(platform_data, PROTEUS_PLUGIN_METADATA_SYMBOL, &metadata_data, &metadata_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  if (metadata_data == NULL || metadata_size != NEXUS_SIZEOF(ProteusPluginMetadata)) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Plugin metadata size mismatch.");

    goto cleanup;
  }

  nexus_memory_bytes_copy(metadata_data, &metadata, NEXUS_SIZEOF(metadata));

  if (metadata.metadata_version != PROTEUS_METADATA_VERSION || metadata.metadata_size != metadata_size ||
      metadata.proteus_abi_version != PROTEUS_ABI_VERSION) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Incompatible plugin metadata.");

    goto cleanup;
  }

  /* --- INTEGRITY HASH CALCULATION --- */

  error = p_plugin_loader_plugin_integrity_hash_get(mapped_data, file_size, metadata_data, metadata_size, digest, &hash_offset);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  /* --- BINARY PATCHING --- */

  nexus_memory_bytes_copy_untraced(digest, (byte *)mapped_data + hash_offset, NEXUS_HASH_SHA256_SIZE);

  /* --- INTEGRITY VERIFICATION --- */

  error = p_plugin_loader_plugin_integrity_hash_get(mapped_data, file_size, metadata_data, metadata_size, verification_digest, NULL);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  if (!nexus_hash_equal_constant_time((const byte *)mapped_data + hash_offset, verification_digest, NEXUS_HASH_SHA256_SIZE)) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Plugin integrity verification failed after sealing.");

    goto cleanup;
  }

  /* --- FILE SYNCHRONIZATION --- */

  if (fsync(nexus_filesystem_file_descriptor_get(file)) != 0) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Failed to synchronize sealed library.");

    goto cleanup;
  }

  error = NEXUS_PROGRAM_ERROR_SUCCESS();

cleanup:

  if (platform_data != NULL) {
    p_dynamic_library_platform_deinitialize(platform_data);
  }

  if (mapped_data != NULL) {
    error = p_seal_error_merge(error, nexus_memory_unmap(mapped_data, mapped_size));
  }

  if (file != NULL) {
    error = p_seal_error_merge(error, nexus_filesystem_file_close(file));
  }

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

int main(int argc, char **argv) {
  NexusPath   path;
  NexusError *error;

  if (argc != 2) {
    p_seal_stderr_print("Usage: proteus_seal <library>");

    return 1;
  }

  if (nexus_strings_string_length_get(argv[1]) > NEXUS_FILESYSTEM_MAX_PATH_LENGTH) {
    p_seal_stderr_print("Library path exceeds maximum length.");

    return 1;
  }

  path = nexus_filesystem_path_create(argv[1]);

  error = p_seal_plugin(&path);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    p_seal_error_print(error);

    return 1;
  }

  error = nexus_stdio_stdout_write_formatted("Successfully sealed '%s'.\n", path.buffer);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    p_seal_error_print(error);

    return 1;
  }

  error = nexus_stdio_stdout_flush();

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    p_seal_error_print(error);

    return 1;
  }

  return 0;
}
