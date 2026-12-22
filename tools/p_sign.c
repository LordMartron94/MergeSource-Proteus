#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>
#include <unistd.h>

#include <nexus.h>
#include "../proteus_plugin_api.h"
#include "../proteus.h"
#include "../src/p_internal.h"

/* Native Linux development utility. The input must be an exclusively owned
   build artifact; do not sign a library in use or a path controlled by others. */
static void p_sign_error_print(NexusError *error) {
  char        buffer[2048];
  NexusError *output_error;

  (void)nexus_program_errors_error_print(error, buffer, sizeof(buffer));
  buffer[sizeof(buffer) - 1U] = '\0';
  output_error                = nexus_stdio_stderr_write_formatted("%s\n", buffer);

  if (output_error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    output_error = nexus_stdio_stderr_flush();
  }

  (void)output_error;
}

static NexusError *p_sign_cleanup_error_merge(NexusError *primary, NexusError *secondary) {
  if (secondary->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    return primary;
  }

  if (primary->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    return secondary;
  }

  p_sign_error_print(secondary);

  return primary;
}

static NexusError *p_sign_private_key_read(const NexusPath *path, byte out_key[NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE]) {
  NexusError      *error;
  NexusFileHandle *file = NULL;
  struct stat      info;
  byte             buffer[NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE + 1U];
  uint_large       bytes_read;
  boolean          reached_eof;

  error = nexus_filesystem_file_open(path, NFM_READ_BINARY, &file);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  if (fstat(nexus_filesystem_file_descriptor_get(file), &info) != 0) {
    error = NEXUS_PROGRAM_ERROR_FROM_ERRNO("Inspecting signing key file");
    goto cleanup;
  }

  if (!S_ISREG(info.st_mode) || info.st_uid != geteuid() || (info.st_mode & (S_IRWXG | S_IRWXO)) != 0 ||
      info.st_size != NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNER_KEY,
                                        "Signing key must be an owned private regular file containing exactly 32 raw seed bytes (chmod 600).");
    goto cleanup;
  }

  error = nexus_filesystem_file_read(file, buffer, sizeof(buffer), &bytes_read, &reached_eof);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  if (bytes_read != NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE || !reached_eof) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNER_KEY, "Incorrect signing seed length.");
    goto cleanup;
  }

cleanup:
  if (file != NULL) {
    error = p_sign_cleanup_error_merge(error, nexus_filesystem_file_close(file));
  }

  if (error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    nexus_memory_bytes_copy_untraced(buffer, out_key, NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE);
  }

  nexus_memory_bytes_clear_secure(buffer, sizeof(buffer));

  return error;
}

static NexusError *p_sign_plugin(const NexusPath *path, const byte private_key[NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE],
                                 byte out_digest[NEXUS_HASH_SHA256_SIZE]) {
  NexusError                  *error;
  NexusFileHandle             *file = NULL;
  uint_large                   file_size;
  void                        *staged           = NULL;
  uint_large                   staged_size      = 0;
  void                        *destination      = NULL;
  uint_large                   destination_size = 0;
  PDynamicLibraryPlatformData *platform_data    = NULL;
  const void                  *metadata_data;
  uint_large                   metadata_size;
  const void                  *signature_data;
  uint_large                   signature_size;
  ProteusPluginMetadata        metadata;
  ProteusPluginSignature       record;
  boolean                      signature_present;
  boolean                      valid;
  byte                         message[P_PLUGIN_SIGNATURE_MESSAGE_SIZE];
  byte                         digest[NEXUS_HASH_SHA256_SIZE];
  uint64                       hash_offset;
  uint64                       signature_offset;

  error = nexus_filesystem_file_open(path, NFM_READ_BINARY_PLUS, &file);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  error = nexus_filesystem_file_size_get(file, &file_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  if (file_size == 0) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Cannot sign an empty library.");
    goto cleanup;
  }
  /* Stage modifications in a copy-on-write mapping; errors before publishing
     leave the original file untouched. */
  error = nexus_memory_map(file, file_size, NMP_READ_WRITE, NMS_PRIVATE, &staged, &staged_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  error = p_dynamic_library_platform_initialize(path, (const byte *)staged, staged_size, NULL, &platform_data);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  error = p_dynamic_library_platform_symbol_inspect(platform_data, PROTEUS_PLUGIN_METADATA_SYMBOL, &metadata_data, &metadata_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  if (metadata_data == NULL || metadata_size != NEXUS_SIZEOF(metadata)) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Invalid plugin metadata size.");
    goto cleanup;
  }

  nexus_memory_bytes_copy(metadata_data, &metadata, sizeof(metadata));

  if (metadata.metadata_version != PROTEUS_METADATA_VERSION || metadata.metadata_size != metadata_size ||
      metadata.proteus_abi_version != PROTEUS_ABI_VERSION) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Signing requires compatible v2 plugin metadata.");
    goto cleanup;
  }

  error = p_dynamic_library_platform_symbol_inspect(platform_data, PROTEUS_PLUGIN_SIGNATURE_SYMBOL, &signature_data, &signature_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  error =
      p_plugin_signature_record_read(staged, staged_size, metadata_data, metadata_size, signature_data, signature_size, &record, &signature_present);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  signature_offset = (uint64)((uintptr_t)signature_data - (uintptr_t)staged);

  /* Populate the signing key before hashing; its bytes are signed. */
  error = nexus_signature_ed25519_public_key_get(private_key, record.public_key);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  nexus_memory_bytes_clear(record.signature, sizeof(record.signature));
  nexus_memory_bytes_copy(&record, (byte *)staged + signature_offset, sizeof(record));
  error = p_plugin_signature_message_get(staged, staged_size, metadata_data, metadata_size, signature_data, signature_size, message);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  error = nexus_signature_ed25519_sign(private_key, message, sizeof(message), record.signature);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  error = nexus_signature_ed25519_verify(record.public_key, message, sizeof(message), record.signature, &valid);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  if (!valid) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "Generated signature failed self-verification.");
    goto cleanup;
  }

  nexus_memory_bytes_copy(&record, (byte *)staged + signature_offset, sizeof(record));

  /* The ordinary seal includes the actual signature bytes. It is calculated
     LAST, preserving the established trusted-hash definition. */
  error = p_plugin_loader_plugin_integrity_hash_get(staged, staged_size, metadata_data, metadata_size, digest, &hash_offset);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  error = nexus_memory_map(file, file_size, NMP_READ_WRITE, NMS_SHARED, &destination, &destination_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  nexus_memory_bytes_copy_untraced(&record, (byte *)destination + signature_offset, sizeof(record));
  nexus_memory_bytes_copy_untraced(digest, (byte *)destination + hash_offset, sizeof(digest));

  if (fsync(nexus_filesystem_file_descriptor_get(file)) != 0) {
    error = NEXUS_PROGRAM_ERROR_FROM_ERRNO("Synchronizing signed plugin");
    goto cleanup;
  }

  nexus_memory_bytes_copy(digest, out_digest, sizeof(digest));
  error = NEXUS_PROGRAM_ERROR_SUCCESS();
cleanup:
  if (platform_data != NULL) {
    p_dynamic_library_platform_deinitialize(platform_data);
  }

  if (destination != NULL) {
    error = p_sign_cleanup_error_merge(error, nexus_memory_unmap(destination, destination_size));
  }

  if (staged != NULL) {
    error = p_sign_cleanup_error_merge(error, nexus_memory_unmap(staged, staged_size));
  }

  if (file != NULL) {
    error = p_sign_cleanup_error_merge(error, nexus_filesystem_file_close(file));
  }

  return error;
}

int main(int argc, char **argv) {
  NexusPath   key_path;
  NexusPath   plugin_path;
  NexusError *error;
  byte        private_key[NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE];
  byte        public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];
  byte        digest[NEXUS_HASH_SHA256_SIZE];
  char        public_string[NEXUS_HASH_HEX_BUFFER_SIZE(NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE)];
  char        digest_string[NEXUS_HASH_HEX_BUFFER_SIZE(NEXUS_HASH_SHA256_SIZE)];
  boolean     public_only;

  if (argc != 3 || nexus_strings_string_length_get(argv[1]) > NEXUS_FILESYSTEM_MAX_PATH_LENGTH ||
      nexus_strings_string_length_get(argv[2]) > NEXUS_FILESYSTEM_MAX_PATH_LENGTH) {
    error = nexus_stdio_stderr_write_cstring("Usage: proteus_sign <plugin> <raw-seed-file>\n"
                                             "       proteus_sign --public-key <raw-seed-file>\n");

    if (error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
      error = nexus_stdio_stderr_flush();
    }

    (void)error;

    return 1;
  }

  public_only = nexus_strings_string_equals(argv[1], "--public-key");
  key_path    = nexus_filesystem_path_create(argv[2]);
  error       = p_sign_private_key_read(&key_path, private_key);

  if (error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    error = nexus_signature_ed25519_public_key_get(private_key, public_key);
  }

  if (error->code == GLOBAL_NEXUS_ERROR_SUCCESS && !public_only) {
    plugin_path = nexus_filesystem_path_create(argv[1]);
    error       = p_sign_plugin(&plugin_path, private_key, digest);
  }

  nexus_memory_bytes_clear_secure(private_key, sizeof(private_key));

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    p_sign_error_print(error);

    return 1;
  }

  nexus_hash_digest_format(public_key, sizeof(public_key), public_string, sizeof(public_string));

  if (public_only) {
    error = nexus_stdio_stdout_write_formatted("%s\n", public_string);
  } else {
    nexus_hash_digest_format(digest, sizeof(digest), digest_string, sizeof(digest_string));
    error = nexus_stdio_stdout_write_formatted("Signed plugin.\nPublic key: %s\nTrusted SHA-256: %s\n", public_string, digest_string);
  }

  if (error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    error = nexus_stdio_stdout_flush();
  }

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    p_sign_error_print(error);

    return 1;
  }

  return 0;
}
