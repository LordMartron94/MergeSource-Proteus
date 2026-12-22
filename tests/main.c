#include <nexus.h>
#include <echo.h>

#include <proteus.h>
#include <proteus_plugin_api.h>

static void p_test_error_check(NexusError *error) {
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }
}

static NexusError *p_test_file_hash_get(const NexusPath *path, byte out_digest[NEXUS_HASH_SHA256_SIZE]) {
  NexusFileHandle *file;
  void            *data;
  uint_large       size;
  uint_large       mapped_size;

  p_test_error_check(nexus_filesystem_file_open(path, NFM_READ_BINARY, &file));
  p_test_error_check(nexus_filesystem_file_size_get(file, &size));
  p_test_error_check(nexus_memory_map(file, size, NMP_READ, NMS_PRIVATE, &data, &mapped_size));
  p_test_error_check(nexus_hash_sha256(data, size, out_digest));
  p_test_error_check(nexus_memory_unmap(data, mapped_size));
  p_test_error_check(nexus_filesystem_file_close(file));

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

int main(int argc, char **argv) {
  EchoRuntime *echo;
  EchoSink    *sink;

  ProteusRuntime *runtime;

  PPluginLoaderConfiguration config;
  PPluginLoader             *loader;
  PPlugin                   *plugin;

  ProteusPluginMetadata metadata;
  NexusPath             path;
  byte                  digest[NEXUS_HASH_SHA256_SIZE];

  char hash_string[NEXUS_HASH_HEX_BUFFER_SIZE(NEXUS_HASH_SHA256_SIZE)];

  /* --- ECHO INITIALIZATION --- */

  p_test_error_check(echo_runtime_create(NULL, &echo));

  p_test_error_check(echo_sink_simple_terminal_create(NULL, NULL, NTP_MILLI_SECOND, &sink));

  p_test_error_check(echo_runtime_sink_register(echo, sink));
  p_test_error_check(echo_runtime_start(echo));

  /* --- PROTEUS INITIALIZATION --- */

  runtime = proteus_runtime_create(echo, NULL);

  nexus_memory_object_clear(config);

  config.strict_mode   = TRUE;
  config.pedantic_mode = TRUE;

  config.security_policy.require_trusted_hash = TRUE;
  config.security_policy.require_signature    = TRUE;

  loader = proteus_plugin_loader_create(runtime, config);

  /* pedantic_mode requires the list of what a plugin may link against. */
  proteus_plugin_loader_dependency_allow(loader, "libc.so.6");
  proteus_plugin_loader_dependency_allow(loader, "libnexus.so");
  proteus_plugin_loader_dependency_allow(loader, "libecho.so");

  {
    PDynamicLibrary       *reference;
    NexusPath              reference_path = nexus_filesystem_path_create(PROTEUS_TEST_PLUGIN_PATH);
    const void            *data;
    uint_large             size;
    ProteusPluginSignature signature;
    byte                   seed[NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE + 1U] = PROTEUS_TEST_SEED_TEXT;
    byte                   public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];

    p_test_error_check(p_test_file_hash_get(&reference_path, digest));
    p_test_error_check(proteus_dynamic_library_create(runtime, &reference_path, PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM, FALSE, &reference));
    p_test_error_check(proteus_dynamic_library_symbol_inspect(reference, PROTEUS_PLUGIN_METADATA_SYMBOL, &data, &size));
    NEXUS_PROGRAM_PRECONDITION(size == NEXUS_SIZEOF(metadata), "reference metadata size");
    nexus_memory_bytes_copy(data, &metadata, NEXUS_SIZEOF(metadata));
    p_test_error_check(proteus_dynamic_library_symbol_inspect(reference, PROTEUS_PLUGIN_SIGNATURE_SYMBOL, &data, &size));
    NEXUS_PROGRAM_PRECONDITION(size == NEXUS_SIZEOF(signature), "reference signature size");
    nexus_memory_bytes_copy(data, &signature, NEXUS_SIZEOF(signature));
    p_test_error_check(nexus_signature_ed25519_public_key_get(seed, public_key));
    NEXUS_PROGRAM_PRECONDITION(nexus_memory_bytes_equal(signature.public_key, public_key, NEXUS_SIZEOF(public_key)), "test signer");
    proteus_plugin_loader_trusted_signer_add(loader, public_key, metadata.plugin_identifier);

    /* The trusted digest comes from the artifact under test, so first show that
       the check rejects a digest that does not match it. */
    {
      byte      wrong_hash[NEXUS_HASH_SHA256_SIZE];
      NexusPath candidate = nexus_filesystem_path_create(PROTEUS_TEST_PLUGIN_PATH);

      nexus_memory_bytes_copy(digest, wrong_hash, NEXUS_SIZEOF(wrong_hash));
      wrong_hash[0] = (byte)(wrong_hash[0] + 1U);
      proteus_plugin_loader_trusted_hash_add(loader, wrong_hash, metadata.plugin_identifier, metadata.plugin_version);

      NEXUS_PROGRAM_PRECONDITION(proteus_plugin_loader_plugin_load(loader, &candidate, &plugin)->code != GLOBAL_NEXUS_ERROR_SUCCESS,
                                 "untrusted digest must be rejected");
      NEXUS_PROGRAM_PRECONDITION(proteus_plugin_loader_trusted_hash_remove(loader, wrong_hash, metadata.plugin_identifier, metadata.plugin_version),
                                 "wrong digest must be registered");
    }

    proteus_plugin_loader_trusted_hash_add(loader, digest, metadata.plugin_identifier, metadata.plugin_version);
    p_test_error_check(proteus_dynamic_library_destroy(reference));
  }

  /* --- PLUGIN LOADING --- */

  path = nexus_filesystem_path_create(argc > 1 ? argv[1] : PROTEUS_TEST_PLUGIN_PATH);

  p_test_error_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin));

  /* --- METADATA INSPECTION --- */

  metadata = proteus_plugin_loader_plugin_metadata_get(loader, plugin);

  nexus_hash_digest_format(digest, NEXUS_HASH_SHA256_SIZE, hash_string, NEXUS_SIZEOF(hash_string));

  p_test_error_check(nexus_stdio_stdout_write_formatted("Plugin name: %s\n"
                                                        "Plugin identifier: %s\n"
                                                        "Hash: %s\n",
                                                        metadata.plugin_name, metadata.plugin_identifier, hash_string));

  /* --- PLUGIN UNLOADING --- */

  p_test_error_check(proteus_plugin_loader_plugin_unload(loader, plugin));

  /* --- RESOURCE DESTRUCTION --- */

  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));

  proteus_plugin_loader_destroy(loader);
  proteus_runtime_destroy(runtime);

  p_test_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  return 0;
}
