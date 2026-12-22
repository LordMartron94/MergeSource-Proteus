#include <nexus.h>
#include <echo.h>

#include <proteus.h>
#include <proteus_plugin_api.h>

#define P_TRUST_CHECK(condition)                                                                                                                     \
  do {                                                                                                                                               \
    if (!(condition)) {                                                                                                                              \
      NEXUS_PROGRAM_PANIC("test failed: %s", #condition);                                                                                            \
    }                                                                                                                                                \
  } while (0)

static void p_trust_error_check(NexusError *error) {
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }
}

/* Summary: TRUE when the loader admits the plugin file; an admitted plugin is destroyed again. */
static boolean p_trust_load_check(PPluginLoader *loader, const char *plugin_path) {
  NexusPath   path   = nexus_filesystem_path_create(plugin_path);
  PPlugin    *plugin = NULL;
  NexusError *error;

  error = proteus_plugin_loader_plugin_load(loader, &path, &plugin);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    P_TRUST_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_UNAUTHENTICATED);
    P_TRUST_CHECK(plugin == NULL);

    return FALSE;
  }

  p_trust_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));

  return TRUE;
}

static void p_trust_hash_add(PPluginLoader *loader, const char *plugin_path, const char *identifier) {
  NexusPath        path = nexus_filesystem_path_create(plugin_path);
  NexusFileHandle *file;
  void            *data;
  uint_large       size;
  uint_large       mapped_size;
  byte             digest[NEXUS_HASH_SHA256_SIZE];

  p_trust_error_check(nexus_filesystem_file_open(&path, NFM_READ_BINARY, &file));
  p_trust_error_check(nexus_filesystem_file_size_get(file, &size));
  p_trust_error_check(nexus_memory_map(file, size, NMP_READ, NMS_PRIVATE, &data, &mapped_size));
  p_trust_error_check(nexus_hash_sha256(data, size, digest));
  p_trust_error_check(nexus_memory_unmap(data, mapped_size));
  p_trust_error_check(nexus_filesystem_file_close(file));

  proteus_plugin_loader_trusted_hash_add(loader, digest, identifier, NEXUS_VERSION_PACK(0, 1, 0, 0));
}

static void p_trust_signer_add(PPluginLoader *loader, const char *seed_text, const char *identifier) {
  byte seed[NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE + 1U];
  byte public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];

  nexus_memory_bytes_copy(seed_text, seed, NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE);
  p_trust_error_check(nexus_signature_ed25519_public_key_get(seed, public_key));
  proteus_plugin_loader_trusted_signer_add(loader, public_key, identifier);
}

static void p_trust_hash_alone_admits(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;

  nexus_memory_object_clear(configuration);
  loader = proteus_plugin_loader_create(runtime, configuration);
  p_trust_hash_add(loader, P_TRUST_UNSIGNED_PATH, "com.acme.x");

  P_TRUST_CHECK(p_trust_load_check(loader, P_TRUST_UNSIGNED_PATH));
  P_TRUST_CHECK(!p_trust_load_check(loader, P_TRUST_SIGNED_PATH));

  proteus_plugin_loader_destroy(loader);
}

static void p_trust_signer_alone_admits(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;

  nexus_memory_object_clear(configuration);
  loader = proteus_plugin_loader_create(runtime, configuration);
  p_trust_signer_add(loader, "another signing seed of 32 bytes", "com.acme.x");

  P_TRUST_CHECK(!p_trust_load_check(loader, P_TRUST_SIGNED_PATH));

  p_trust_signer_add(loader, PROTEUS_TEST_SEED_TEXT, "com.acme.x");

  P_TRUST_CHECK(p_trust_load_check(loader, P_TRUST_SIGNED_PATH));
  P_TRUST_CHECK(!p_trust_load_check(loader, P_TRUST_UNSIGNED_PATH));

  proteus_plugin_loader_destroy(loader);
}

static void p_trust_required_forms(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;

  nexus_memory_object_clear(configuration);
  configuration.security_policy.require_signature = TRUE;
  loader                                          = proteus_plugin_loader_create(runtime, configuration);
  p_trust_hash_add(loader, P_TRUST_UNSIGNED_PATH, "com.acme.x");

  P_TRUST_CHECK(!p_trust_load_check(loader, P_TRUST_UNSIGNED_PATH));

  proteus_plugin_loader_destroy(loader);

  nexus_memory_object_clear(configuration);
  configuration.security_policy.require_trusted_hash = TRUE;
  loader                                             = proteus_plugin_loader_create(runtime, configuration);
  p_trust_signer_add(loader, PROTEUS_TEST_SEED_TEXT, "com.acme.x");

  P_TRUST_CHECK(!p_trust_load_check(loader, P_TRUST_SIGNED_PATH));

  p_trust_hash_add(loader, P_TRUST_SIGNED_PATH, "com.acme.x");

  P_TRUST_CHECK(p_trust_load_check(loader, P_TRUST_SIGNED_PATH));

  proteus_plugin_loader_destroy(loader);

  /* pedantic_mode implies require_signature. */
  nexus_memory_object_clear(configuration);
  configuration.pedantic_mode = TRUE;
  loader                      = proteus_plugin_loader_create(runtime, configuration);
  p_trust_hash_add(loader, P_TRUST_UNSIGNED_PATH, "com.acme.x");

  P_TRUST_CHECK(!p_trust_load_check(loader, P_TRUST_UNSIGNED_PATH));

  proteus_plugin_loader_destroy(loader);
}

static void p_trust_unauthenticated_opt_in(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;

  nexus_memory_object_clear(configuration);
  configuration.security_policy.allow_unauthenticated = TRUE;
  loader                                              = proteus_plugin_loader_create(runtime, configuration);

  P_TRUST_CHECK(p_trust_load_check(loader, P_TRUST_UNSIGNED_PATH));
  P_TRUST_CHECK(p_trust_load_check(loader, P_TRUST_SIGNED_PATH));

  proteus_plugin_loader_destroy(loader);
}

static void p_trust_signer_namespace(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;

  nexus_memory_object_clear(configuration);
  loader = proteus_plugin_loader_create(runtime, configuration);
  p_trust_signer_add(loader, PROTEUS_TEST_SEED_TEXT, "com.acme.*");

  P_TRUST_CHECK(p_trust_load_check(loader, P_TRUST_SIGNED_PATH));
  P_TRUST_CHECK(!p_trust_load_check(loader, P_TRUST_NAMESPACE_ROOT_PATH));

  proteus_plugin_loader_destroy(loader);
}

static void p_trust_zeroed_refuses(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;

  nexus_memory_object_clear(configuration);
  loader = proteus_plugin_loader_create(runtime, configuration);

  P_TRUST_CHECK(!p_trust_load_check(loader, P_TRUST_UNSIGNED_PATH));
  P_TRUST_CHECK(!p_trust_load_check(loader, P_TRUST_SIGNED_PATH));

  proteus_plugin_loader_destroy(loader);
}

int main(void) {
  EchoRuntime    *echo;
  ProteusRuntime *runtime;

  p_trust_error_check(echo_runtime_create(NULL, &echo));
  p_trust_error_check(echo_runtime_start(echo));
  runtime = proteus_runtime_create(echo, NULL);

  p_trust_zeroed_refuses(runtime);
  p_trust_hash_alone_admits(runtime);
  p_trust_signer_alone_admits(runtime);
  p_trust_required_forms(runtime);
  p_trust_unauthenticated_opt_in(runtime);
  p_trust_signer_namespace(runtime);

  proteus_runtime_destroy(runtime);
  p_trust_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  return 0;
}
