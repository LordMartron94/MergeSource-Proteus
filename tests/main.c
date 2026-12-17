#include <nexus.h>
#include <echo.h>

#include <proteus.h>

static void p_test_error_check(NexusError *error) {
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }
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

  char hash_string[NEXUS_HASH_HEX_BUFFER_SIZE(NEXUS_HASH_SHA256_SIZE)];

  /* --- ECHO INITIALIZATION --- */

  p_test_error_check(echo_runtime_create(NULL, &echo));

  p_test_error_check(echo_sink_simple_terminal_create(NULL, NULL, NTP_MILLI_SECOND, &sink));

  p_test_error_check(echo_runtime_sink_register(echo, sink));
  p_test_error_check(echo_runtime_start(echo));

  /* --- PROTEUS INITIALIZATION --- */

  runtime = proteus_runtime_create(echo, NULL);

  nexus_memory_object_clear(config);

  config.structural_validation.strict_mode   = TRUE;
  config.structural_validation.pedantic_mode = TRUE;

  config.security_policy.require_integrity_hash = TRUE;
  config.security_policy.require_trusted_hash   = TRUE;
  config.security_policy.require_signature      = TRUE;
  config.security_policy.require_trusted_signer = TRUE;

  loader = proteus_plugin_loader_create(runtime, config);

  p_test_error_check(proteus_plugin_loader_trusted_signer_add_from_string(loader, "6136ed5968711a0cc7f0481c858c3aea561da10f353a5846341461787593434f",
                                                                          "proteus.test.hello_world"));
  p_test_error_check(proteus_plugin_loader_trusted_hash_add_from_string(loader, "d0687a313cd5507bd384c050eca2e8bde9acfe4d196d329eb85e653f6181aed6",
                                                                        "proteus.test.hello_world", NEXUS_VERSION_PACK(0, 1, 0, 0)));

  /* --- PLUGIN LOADING --- */

  path = nexus_filesystem_path_create(argc > 1 ? argv[1] : PROTEUS_TEST_PLUGIN_PATH);

  p_test_error_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin));

  /* --- METADATA INSPECTION --- */

  metadata = proteus_plugin_loader_plugin_metadata_get(loader, plugin);

  nexus_hash_digest_format(metadata.sha256_hash_integrity, NEXUS_HASH_SHA256_SIZE, hash_string, NEXUS_SIZEOF(hash_string));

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
