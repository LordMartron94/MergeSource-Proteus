#include <stddef.h>
#include <stdint.h>

#include <nexus.h>
#include <echo.h>

#include "../proteus.h"
#include "../proteus_plugin_api.h"
#include "./p_internal.h"

struct PPluginLoader {
  ProteusRuntime *runtime;

  PPluginLoaderConfiguration config;
  NexusDataHashMap          *trusted_plugin_hashes; /* Owns one NexusDataList of digests per key. */

  NexusDataHashMap *trusted_plugin_signers; /* Identifier + public key -> presence. */

  uint_large plugin_count;

  PPlugin *pending_cleanup;
};

struct PPlugin {
  PPluginLoader   *owner;
  PDynamicLibrary *library;

  ProteusPluginMetadata   metadata;
  ProteusPluginDescriptor descriptor;

  boolean library_loaded;
  boolean plugin_initialized;

  void *user_data;

  PPlugin *next_pending_cleanup;
};

/* ---------------------------------------------------------------------------- */
/* INTERNAL                                                                     */
/* ---------------------------------------------------------------------------- */

static boolean p_plugin_string_validate(const char *string, uint_large capacity) {
  uint_large i;

  if (capacity == 0 || string[0] == '\0') {
    return FALSE;
  }

  for (i = 0; i < capacity; i++) {
    if (string[i] == '\0') {
      return TRUE;
    }
  }

  return FALSE;
}

/* Summary: TRUE when the root cause of a forwarded failure is a resident image. */
static boolean p_plugin_residency_check(const NexusError *error) {
  while (error->code == GLOBAL_NEXUS_ERROR_FORWARD && error->contained_error != NULL) {
    error = error->contained_error;
  }

  return error->code == GLOBAL_PROTEUS_LIBRARY_RESIDENT;
}

static void p_plugin_error_log(PPluginLoader *loader, NexusError *error) {
  char buffer[512];

  (void)nexus_program_errors_error_print(error, buffer, NEXUS_SIZEOF(buffer));

  buffer[NEXUS_SIZEOF(buffer) - 1U] = '\0';

  echo_error(loader->runtime->log_context, "%s", buffer);
}

/*
Plugin-originated errors must not be retained across library unloading.
Construct an independent, host-owned error instead.
*/
static NexusError *p_plugin_callback_error_create(PPluginLoader *loader, PPlugin *plugin, NexusError *error, NexusErrorCode code,
                                                  const char *operation) {
  if (error != NULL) {
    p_plugin_error_log(loader, error);
  }

  return NEXUS_PROGRAM_ERROR_FAILURE(code, "plugin '%s' failed during %s", plugin->metadata.plugin_identifier, operation);
}

static NexusError *p_plugin_library_unload(PPlugin *plugin) {
  NexusError *error;

  if (!plugin->library_loaded) {
    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  error = proteus_dynamic_library_unload(plugin->library);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  plugin->library_loaded    = FALSE;
  plugin->descriptor.load   = NULL;
  plugin->descriptor.unload = NULL;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *p_plugin_library_release(PPlugin *plugin) {
  NexusError *error;

  error = p_plugin_library_unload(plugin);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  error = proteus_dynamic_library_destroy(plugin->library);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  plugin->library = NULL;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/*
Preserve the original failure. If rollback itself fails,
retain ownership so that cleanup can be attempted again.
*/
static void p_plugin_loader_rollback(PPluginLoader *loader, PPlugin *plugin) {
  NexusError *error;

  error = p_plugin_library_release(plugin);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    echo_error(loader->runtime->log_context, "Failed to clean up partially loaded plugin.");

    p_plugin_error_log(loader, error);

    plugin->next_pending_cleanup = loader->pending_cleanup;
    loader->pending_cleanup      = plugin;

    return;
  }

  nexus_memory_deallocate(plugin);
}

/* ---------------------------------------------------------------------------- */
/* LOADER                                                                       */
/* ---------------------------------------------------------------------------- */

typedef byte PPluginTrustedHashKey[PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U + NEXUS_SIZEOF(NexusSemanticVersion)];

static void p_plugin_trusted_hash_key_create(const char *plugin_identifier, NexusSemanticVersion plugin_version, PPluginTrustedHashKey out_key) {
  uint_large identifier_length;

  NEXUS_PROGRAM_PRECONDITION(plugin_identifier != NULL, "plugin_identifier must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_key != NULL, "out_key must not be NULL");

  NEXUS_PROGRAM_PRECONDITION(p_plugin_string_validate(plugin_identifier, PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U), "Invalid plugin identifier.");

  identifier_length = nexus_strings_string_length_get(plugin_identifier);

  nexus_memory_bytes_clear(out_key, NEXUS_SIZEOF(PPluginTrustedHashKey));

  nexus_memory_bytes_copy(plugin_identifier, out_key, identifier_length);
  nexus_memory_bytes_copy(&plugin_version, out_key + PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U, NEXUS_SIZEOF(plugin_version));
}

/* The hashmap stores pointer bytes, not the lists themselves. Use the actual
   pointer width, including when Nexus simulates another architecture. */
static NexusDataList *p_plugin_trusted_hashes_get(const PPluginLoader *loader, const PPluginTrustedHashKey key) {
  NexusDataList *hashes;

  if (!nexus_data_hashmap_get_copy(loader->trusted_plugin_hashes, key, (void *)&hashes)) {
    return NULL;
  }

  return hashes;
}

static boolean p_plugin_trusted_hash_index_get(const NexusDataList *hashes, const byte digest[NEXUS_HASH_SHA256_SIZE], uint_large *out_index) {
  uint_large i;
  uint_large count;

  if (hashes == NULL) {
    return FALSE;
  }

  count = nexus_data_list_length_get(hashes);

  for (i = 0; i < count; i++) {
    if (nexus_hash_equal_constant_time(nexus_data_list_at_const(hashes, i), digest, NEXUS_HASH_SHA256_SIZE)) {
      if (out_index != NULL) {
        *out_index = i;
      }

      return TRUE;
    }
  }

  return FALSE;
}

static uint_large p_plugin_trusted_hashes_remove_key(PPluginLoader *loader, const PPluginTrustedHashKey key) {
  NexusDataList *hashes;
  uint_large     count;

  if (!nexus_data_hashmap_remove(loader->trusted_plugin_hashes, key, (void *)&hashes)) {
    return 0;
  }

  count = nexus_data_list_length_get(hashes);
  nexus_data_list_destroy(hashes);

  return count;
}

static void p_plugin_trusted_hashes_clear_internal(PPluginLoader *loader) {
  NexusDataHashMapEnumerator enumerator;
  NexusDataList             *hashes;
  void                      *value;

  nexus_data_hashmap_enumerator_initialize(loader->trusted_plugin_hashes, &enumerator);

  while (nexus_data_hashmap_enumerator_next(&enumerator, NULL, &value)) {
    nexus_memory_bytes_copy(value, (void *)&hashes, NEXUS_SIZEOF(NexusDataList *));
    nexus_data_list_destroy(hashes);
  }

  /* Structural mutation must occur only after enumeration completes. */
  nexus_data_hashmap_clear(loader->trusted_plugin_hashes);
}

static void p_plugin_trusted_hash_revocation_log(PPluginLoader *loader, const char *plugin_identifier, const char *version_string) {
  if (!loader->config.security_policy.require_trusted_hash) {
    echo_warning(loader->runtime->log_context, "plugin '%s@%s' no longer has trusted hashes; trusted hash verification is optional",
                 plugin_identifier, version_string);
  }
}

static NexusError *p_plugin_loader_plugin_hashes_validate(PPluginLoader *loader, PPlugin *plugin, const void *metadata_data,
                                                          uint_large metadata_size) {
  static const byte zero_hash[NEXUS_HASH_SHA256_SIZE] = {0};

  NexusError *error;

  PPluginTrustedHashKey key;
  const NexusDataList  *trusted_hashes;
  uint_large            trusted_hash_count;

  boolean integrity_hash_present;
  byte    computed_hash[NEXUS_HASH_SHA256_SIZE];

  const void *library_data;
  uint64      library_size;

  char version_string[64];
  char hash_string[NEXUS_HASH_HEX_BUFFER_SIZE(NEXUS_HASH_SHA256_SIZE)];

  /* --- HASH PRESENCE --- */

  integrity_hash_present = !nexus_hash_equal_constant_time(plugin->metadata.sha256_hash_integrity, zero_hash, NEXUS_HASH_SHA256_SIZE);

  p_plugin_trusted_hash_key_create(plugin->metadata.plugin_identifier, plugin->metadata.plugin_version, key);

  trusted_hashes     = p_plugin_trusted_hashes_get(loader, key);
  trusted_hash_count = trusted_hashes != NULL ? nexus_data_list_length_get(trusted_hashes) : 0;

  nexus_version_format(plugin->metadata.plugin_version, version_string, NEXUS_SIZEOF(version_string));

  echo_debug(loader->runtime->log_context, "validating hashes of plugin '%s@%s' {integrity_present=%s,trusted_count=%llu}",
             plugin->metadata.plugin_identifier, version_string, integrity_hash_present ? "TRUE" : "FALSE", (unsigned long long)trusted_hash_count);

  /* --- INTEGRITY POLICY VALIDATION --- */

  if (loader->config.security_policy.require_integrity_hash && !integrity_hash_present) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' is missing a required integrity hash",
                                       plugin->metadata.plugin_identifier);
  }

  /* --- TRUST POLICY VALIDATION --- */

  if (loader->config.security_policy.require_trusted_hash && trusted_hash_count == 0) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s@%s' has no associated trusted hash",
                                       plugin->metadata.plugin_identifier, version_string);
  }

  /* --- OPTIONAL VERIFICATION --- */

  if (!integrity_hash_present && trusted_hash_count == 0) {
    echo_debug(loader->runtime->log_context, "plugin '%s@%s' has no applicable hashes; skipping optional hash verification",
               plugin->metadata.plugin_identifier, version_string);

    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  /* --- HASH CALCULATION --- */

  p_dynamic_library_mapped_data_get(plugin->library, &library_data, &library_size);

  error = p_plugin_loader_plugin_integrity_hash_get(library_data, library_size, metadata_data, metadata_size, computed_hash, NULL);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "issue getting integrity hash of plugin '%s'",
                                     plugin->metadata.plugin_identifier);
  }

  nexus_hash_digest_format(computed_hash, NEXUS_HASH_SHA256_SIZE, hash_string, NEXUS_SIZEOF(hash_string));

  echo_debug(loader->runtime->log_context, "computed SHA-256 of plugin '%s@%s': %s", plugin->metadata.plugin_identifier, version_string, hash_string);

  /* --- INTEGRITY HASH VERIFICATION --- */

  if (integrity_hash_present) {
    if (!nexus_hash_equal_constant_time(computed_hash, plugin->metadata.sha256_hash_integrity, NEXUS_HASH_SHA256_SIZE)) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' integrity hash mismatch",
                                         plugin->metadata.plugin_identifier);
    }

    echo_debug(loader->runtime->log_context, "plugin '%s@%s' passed embedded integrity hash verification", plugin->metadata.plugin_identifier,
               version_string);
  }

  /* --- TRUSTED HASH VERIFICATION --- */

  if (trusted_hash_count != 0) {
    if (!p_plugin_trusted_hash_index_get(trusted_hashes, computed_hash, NULL)) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s@%s' does not match any externally trusted hash",
                                         plugin->metadata.plugin_identifier, version_string);
    }

    echo_info(loader->runtime->log_context, "plugin '%s@%s' matched a trusted SHA-256 digest: %s", plugin->metadata.plugin_identifier, version_string,
              hash_string);
  } else {
    echo_debug(loader->runtime->log_context, "plugin '%s@%s' has no registered trusted hashes; skipping optional trusted hash verification",
               plugin->metadata.plugin_identifier, version_string);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/* ---------------------------------------------------------------------------- */
/* TRUSTED SIGNERS                                                               */
/* ---------------------------------------------------------------------------- */

typedef byte PPluginTrustedSignerKey[PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U + NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];

static void p_plugin_trusted_signer_key_create(const char *plugin_identifier, const byte public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE],
                                               PPluginTrustedSignerKey out_key) {
  static const byte zero_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE] = {0};
  uint_large        length;

  NEXUS_PROGRAM_PRECONDITION(plugin_identifier != NULL && public_key != NULL && out_key != NULL, "Invalid signer registry key.");
  NEXUS_PROGRAM_PRECONDITION(p_plugin_string_validate(plugin_identifier, PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U), "Invalid plugin identifier.");
  NEXUS_PROGRAM_PRECONDITION(!nexus_hash_equal_constant_time(public_key, zero_key, sizeof(zero_key)), "An all-zero public key is not a signer.");
  length = nexus_strings_string_length_get(plugin_identifier);
  nexus_memory_bytes_clear(out_key, NEXUS_SIZEOF(PPluginTrustedSignerKey));
  nexus_memory_bytes_copy(plugin_identifier, out_key, length);
  nexus_memory_bytes_copy(public_key, out_key + PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U, NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE);
}

void proteus_plugin_loader_trusted_signer_add(PPluginLoader *loader, const byte public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE],
                                              const char *plugin_identifier) {
  static const byte       present = 1U;
  PPluginTrustedSignerKey key;
  char                    key_string[NEXUS_HASH_HEX_BUFFER_SIZE(NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE)];

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  p_plugin_trusted_signer_key_create(plugin_identifier, public_key, key);

  if (nexus_data_hashmap_contains(loader->trusted_plugin_signers, key)) {
    echo_debug(loader->runtime->log_context, "signer already registered for plugin '%s'", plugin_identifier);

    return;
  }

  nexus_data_hashmap_put(loader->trusted_plugin_signers, key, &present);
  nexus_hash_digest_format(public_key, NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE, key_string, sizeof(key_string));
  echo_info(loader->runtime->log_context, "registered trusted Ed25519 signer for plugin '%s': %s", plugin_identifier, key_string);
}

NexusError *proteus_plugin_loader_trusted_signer_add_from_string(PPluginLoader *loader, const char *public_key_hex, const char *plugin_identifier) {
  static const byte zero_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE] = {0};
  byte              public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];

  NEXUS_PROGRAM_PRECONDITION(loader != NULL && public_key_hex != NULL && plugin_identifier != NULL, "Invalid signer registration arguments.");
  NEXUS_PROGRAM_PRECONDITION(p_plugin_string_validate(plugin_identifier, PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U), "Invalid plugin identifier.");

  if (!nexus_hash_digest_parse(public_key_hex, public_key, sizeof(public_key)) ||
      nexus_hash_equal_constant_time(public_key, zero_key, sizeof(zero_key))) {
    echo_warning(loader->runtime->log_context, "invalid Ed25519 signer key supplied for plugin '%s'", plugin_identifier);

    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNER_KEY, "Expected a nonzero 32-byte Ed25519 public key in hexadecimal.");
  }

  proteus_plugin_loader_trusted_signer_add(loader, public_key, plugin_identifier);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

boolean proteus_plugin_loader_trusted_signer_remove(PPluginLoader *loader, const byte public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE],
                                                    const char *plugin_identifier) {
  PPluginTrustedSignerKey key;
  char                    key_string[NEXUS_HASH_HEX_BUFFER_SIZE(NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE)];

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  p_plugin_trusted_signer_key_create(plugin_identifier, public_key, key);

  if (!nexus_data_hashmap_remove(loader->trusted_plugin_signers, key, NULL)) {
    return FALSE;
  }

  nexus_hash_digest_format(public_key, NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE, key_string, sizeof(key_string));
  echo_info(loader->runtime->log_context, "revoked trusted Ed25519 signer for plugin '%s': %s", plugin_identifier, key_string);

  if (!loader->config.security_policy.require_trusted_signer) {
    echo_warning(loader->runtime->log_context, "trusted signers are optional; revocation alone does not deny an untrusted signature");
  }

  return TRUE;
}

boolean proteus_plugin_loader_trusted_signer_contains(const PPluginLoader *loader, const byte public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE],
                                                      const char *plugin_identifier) {
  PPluginTrustedSignerKey key;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  p_plugin_trusted_signer_key_create(plugin_identifier, public_key, key);

  return nexus_data_hashmap_contains(loader->trusted_plugin_signers, key);
}

void proteus_plugin_loader_trusted_signers_clear(PPluginLoader *loader) {
  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  nexus_data_hashmap_clear(loader->trusted_plugin_signers);
  echo_info(loader->runtime->log_context, "cleared trusted plugin signer registry");

  if (!loader->config.security_policy.require_trusted_signer) {
    echo_warning(loader->runtime->log_context, "trusted signer verification remains optional");
  }
}

static NexusError *p_plugin_loader_plugin_signature_validate(PPluginLoader *loader, PPlugin *plugin, const void *metadata_data,
                                                             uint_large metadata_size) {
  NexusError            *error;
  const void            *library_data;
  uint64                 library_size;
  const void            *signature_data;
  uint_large             signature_size;
  ProteusPluginSignature record;
  boolean                signature_present = FALSE;
  boolean                signature_valid;
  boolean                signer_trusted;
  byte                   message[P_PLUGIN_SIGNATURE_MESSAGE_SIZE];
  char                   key_string[NEXUS_HASH_HEX_BUFFER_SIZE(NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE)];

  /* Legacy v1 plugins have no signing contract. A v2 record is mandatory,
     even for unsigned plugins; a lookup failure must never mean unsigned. */
  if (plugin->metadata.metadata_version == PROTEUS_METADATA_VERSION) {
    error = proteus_dynamic_library_symbol_inspect(plugin->library, PROTEUS_PLUGIN_SIGNATURE_SYMBOL, &signature_data, &signature_size);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "plugin '%s' has no inspectable v2 signature record",
                                       plugin->metadata.plugin_identifier);
    }

    p_dynamic_library_mapped_data_get(plugin->library, &library_data, &library_size);
    error = p_plugin_signature_record_read(library_data, library_size, metadata_data, metadata_size, signature_data, signature_size, &record,
                                           &signature_present);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "plugin '%s' has an invalid signature record",
                                       plugin->metadata.plugin_identifier);
    }
  }

  if (!signature_present) {
    if (loader->config.security_policy.require_signature || loader->config.security_policy.require_trusted_signer) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "plugin '%s' is missing a required signature",
                                         plugin->metadata.plugin_identifier);
    }

    echo_debug(loader->runtime->log_context, "plugin '%s' is unsigned; signature is optional", plugin->metadata.plugin_identifier);

    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  signer_trusted = proteus_plugin_loader_trusted_signer_contains(loader, record.public_key, plugin->metadata.plugin_identifier);

  if (loader->config.security_policy.require_trusted_signer && !signer_trusted) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "plugin '%s' has no authorized signer key",
                                       plugin->metadata.plugin_identifier);
  }

  error = p_plugin_signature_message_get(library_data, library_size, metadata_data, metadata_size, signature_data, signature_size, message);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "plugin '%s' signature message calculation failed",
                                     plugin->metadata.plugin_identifier);
  }

  error = nexus_signature_ed25519_verify(record.public_key, message, sizeof(message), record.signature, &signature_valid);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "plugin '%s' signature backend failed",
                                     plugin->metadata.plugin_identifier);
  }

  if (!signature_valid) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "plugin '%s' signature verification failed",
                                       plugin->metadata.plugin_identifier);
  }

  nexus_hash_digest_format(record.public_key, NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE, key_string, sizeof(key_string));

  if (signer_trusted) {
    echo_info(loader->runtime->log_context, "plugin '%s' signature verified under authorized key %s", plugin->metadata.plugin_identifier, key_string);
  } else {
    echo_warning(loader->runtime->log_context, "plugin '%s' has a valid but UNTRUSTED signature under key %s", plugin->metadata.plugin_identifier,
                 key_string);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

PPluginLoader *proteus_plugin_loader_create(ProteusRuntime *runtime, PPluginLoaderConfiguration config) {
  PPluginLoader         *loader;
  NexusDataHashMapConfig hashmap_cfg;
  NexusError            *error;

  NEXUS_PROGRAM_PRECONDITION(runtime != NULL, "runtime must not be NULL");

  loader                         = (PPluginLoader *)nexus_memory_allocate(NEXUS_SIZEOF(*loader));
  loader->runtime                = runtime;
  loader->config                 = config;
  loader->plugin_count           = 0;
  loader->pending_cleanup        = NULL;
  loader->trusted_plugin_hashes  = NULL;
  loader->trusted_plugin_signers = NULL;

  nexus_data_hashmap_config_initialize(&hashmap_cfg, NEXUS_SIZEOF(PPluginTrustedHashKey), NEXUS_SIZEOF(NexusDataList *));

  error = nexus_data_hashmap_create(&hashmap_cfg, &loader->trusted_plugin_hashes);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    nexus_memory_deallocate(loader);

    NEXUS_PROGRAM_PANIC_ERROR(error);
  }

  nexus_data_hashmap_config_initialize(&hashmap_cfg, NEXUS_SIZEOF(PPluginTrustedSignerKey), NEXUS_SIZEOF(byte));
  error = nexus_data_hashmap_create(&hashmap_cfg, &loader->trusted_plugin_signers);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    nexus_data_hashmap_destroy(loader->trusted_plugin_hashes);
    nexus_memory_deallocate(loader);
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }

  echo_info(runtime->log_context,
            "Loader initialized with "
            "{strict=%s,pedantic=%s,require_integrity_hash=%s,require_trusted_hash=%s,require_signature=%s,require_trusted_signer=%s,allow_noexec_"
            "source=%s}",
            config.structural_validation.strict_mode ? "TRUE" : "FALSE", config.structural_validation.pedantic_mode ? "TRUE" : "FALSE",
            config.security_policy.require_integrity_hash ? "TRUE" : "FALSE", config.security_policy.require_trusted_hash ? "TRUE" : "FALSE",
            config.security_policy.require_signature ? "TRUE" : "FALSE", config.security_policy.require_trusted_signer ? "TRUE" : "FALSE",
            config.security_policy.allow_noexec_source ? "TRUE" : "FALSE");

  return loader;
}

void proteus_plugin_loader_destroy(PPluginLoader *loader) {
  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(loader->plugin_count == 0, "all plugins must be destroyed before destroying the loader");

  while (loader->pending_cleanup != NULL) {
    PPlugin    *plugin = loader->pending_cleanup;
    NexusError *error;

    error = p_plugin_library_release(plugin);

    /* A resident image keeps its library and snapshot until process exit, so
       that its descriptor alias cannot be reused. */
    if (p_plugin_residency_check(error)) {
      echo_warning(loader->runtime->log_context, "plugin '%s' stays resident until process exit", plugin->metadata.plugin_identifier);
    } else if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      NEXUS_PROGRAM_PANIC_ERROR(error);
    }

    loader->pending_cleanup = plugin->next_pending_cleanup;

    nexus_memory_deallocate(plugin);
  }

  p_plugin_trusted_hashes_clear_internal(loader);
  nexus_data_hashmap_destroy(loader->trusted_plugin_hashes);
  nexus_data_hashmap_destroy(loader->trusted_plugin_signers);

  echo_debug(loader->runtime->log_context, "destroyed plugin loader");

  nexus_memory_deallocate(loader);
}

void proteus_plugin_loader_trusted_hash_add(PPluginLoader *loader, const byte trusted_sha256_hash[NEXUS_HASH_SHA256_SIZE],
                                            const char *plugin_identifier, NexusSemanticVersion plugin_version) {
  PPluginTrustedHashKey key;
  NexusDataList        *hashes;
  char                  version_string[64];
  char                  hash_string[NEXUS_HASH_HEX_BUFFER_SIZE(NEXUS_HASH_SHA256_SIZE)];

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(trusted_sha256_hash != NULL, "trusted_sha256_hash must not be NULL");

  p_plugin_trusted_hash_key_create(plugin_identifier, plugin_version, key);
  hashes = p_plugin_trusted_hashes_get(loader, key);

  nexus_version_format(plugin_version, version_string, NEXUS_SIZEOF(version_string));
  nexus_hash_digest_format(trusted_sha256_hash, NEXUS_HASH_SHA256_SIZE, hash_string, NEXUS_SIZEOF(hash_string));

  if (p_plugin_trusted_hash_index_get(hashes, trusted_sha256_hash, NULL)) {
    echo_debug(loader->runtime->log_context, "trusted SHA-256 digest already registered for plugin '%s@%s': %s", plugin_identifier, version_string,
               hash_string);

    return;
  }

  if (hashes == NULL) {
    hashes = nexus_data_list_create(NEXUS_HASH_SHA256_SIZE, 4U);
    (void)nexus_data_list_append(hashes, trusted_sha256_hash);
    nexus_data_hashmap_put(loader->trusted_plugin_hashes, key, (void *)&hashes);
  } else {
    (void)nexus_data_list_append(hashes, trusted_sha256_hash);
  }

  echo_info(loader->runtime->log_context, "registered trusted SHA-256 digest for plugin '%s@%s': %s (count=%llu)", plugin_identifier, version_string,
            hash_string, (unsigned long long)nexus_data_list_length_get(hashes));
}

NexusError *proteus_plugin_loader_trusted_hash_add_from_string(PPluginLoader *loader, const char *trusted_sha256_hash, const char *plugin_identifier,
                                                               NexusSemanticVersion plugin_version) {
  byte digest[NEXUS_HASH_SHA256_SIZE];

  NEXUS_PROGRAM_PRECONDITION(loader != NULL && trusted_sha256_hash != NULL && plugin_identifier != NULL,
                             "Invalid trusted hash registration arguments.");
  NEXUS_PROGRAM_PRECONDITION(p_plugin_string_validate(plugin_identifier, PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U), "Invalid plugin identifier.");

  if (!nexus_hash_digest_parse(trusted_sha256_hash, digest, sizeof(digest))) {
    echo_warning(loader->runtime->log_context, "invalid trusted SHA-256 digest supplied for plugin '%s'", plugin_identifier);

    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_TRUSTED_HASH, "Expected 64 hexadecimal digest characters.");
  }

  proteus_plugin_loader_trusted_hash_add(loader, digest, plugin_identifier, plugin_version);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

boolean proteus_plugin_loader_trusted_hash_remove(PPluginLoader *loader, const byte trusted_sha256_hash[NEXUS_HASH_SHA256_SIZE],
                                                  const char *plugin_identifier, NexusSemanticVersion plugin_version) {
  PPluginTrustedHashKey key;
  NexusDataList        *hashes;
  uint_large            index;
  uint_large            remaining;
  boolean               removed;
  char                  version_string[64];
  char                  hash_string[NEXUS_HASH_HEX_BUFFER_SIZE(NEXUS_HASH_SHA256_SIZE)];

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(trusted_sha256_hash != NULL, "trusted_sha256_hash must not be NULL");

  p_plugin_trusted_hash_key_create(plugin_identifier, plugin_version, key);
  hashes = p_plugin_trusted_hashes_get(loader, key);

  nexus_version_format(plugin_version, version_string, NEXUS_SIZEOF(version_string));
  nexus_hash_digest_format(trusted_sha256_hash, NEXUS_HASH_SHA256_SIZE, hash_string, NEXUS_SIZEOF(hash_string));

  if (!p_plugin_trusted_hash_index_get(hashes, trusted_sha256_hash, &index)) {
    echo_debug(loader->runtime->log_context, "trusted SHA-256 digest not registered for plugin '%s@%s': %s", plugin_identifier, version_string,
               hash_string);

    return FALSE;
  }

  nexus_data_list_remove(hashes, index, NULL);
  remaining = nexus_data_list_length_get(hashes);

  if (remaining == 0) {
    removed = nexus_data_hashmap_remove(loader->trusted_plugin_hashes, key, NULL);
    NEXUS_PROGRAM_PRECONDITION(removed, "Trusted hash registry is inconsistent.");

    nexus_data_list_destroy(hashes);
  }

  echo_info(loader->runtime->log_context, "revoked trusted SHA-256 digest for plugin '%s@%s': %s (remaining=%llu)", plugin_identifier, version_string,
            hash_string, (unsigned long long)remaining);

  if (remaining == 0) {
    p_plugin_trusted_hash_revocation_log(loader, plugin_identifier, version_string);
  }

  return TRUE;
}

boolean proteus_plugin_loader_trusted_hash_exists(const PPluginLoader *loader, const char *plugin_identifier, NexusSemanticVersion plugin_version) {
  return proteus_plugin_loader_trusted_hash_count_get(loader, plugin_identifier, plugin_version) != 0;
}

boolean proteus_plugin_loader_trusted_hash_contains(const PPluginLoader *loader, const byte trusted_sha256_hash[NEXUS_HASH_SHA256_SIZE],
                                                    const char *plugin_identifier, NexusSemanticVersion plugin_version) {
  PPluginTrustedHashKey key;
  const NexusDataList  *hashes;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(trusted_sha256_hash != NULL, "trusted_sha256_hash must not be NULL");

  p_plugin_trusted_hash_key_create(plugin_identifier, plugin_version, key);
  hashes = p_plugin_trusted_hashes_get(loader, key);

  return p_plugin_trusted_hash_index_get(hashes, trusted_sha256_hash, NULL);
}

uint_large proteus_plugin_loader_trusted_hash_count_get(const PPluginLoader *loader, const char *plugin_identifier,
                                                        NexusSemanticVersion plugin_version) {
  PPluginTrustedHashKey key;
  const NexusDataList  *hashes;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");

  p_plugin_trusted_hash_key_create(plugin_identifier, plugin_version, key);
  hashes = p_plugin_trusted_hashes_get(loader, key);

  return hashes != NULL ? nexus_data_list_length_get(hashes) : 0;
}

uint_large proteus_plugin_loader_trusted_hashes_remove(PPluginLoader *loader, const char *plugin_identifier, NexusSemanticVersion plugin_version) {
  PPluginTrustedHashKey key;
  uint_large            count;
  char                  version_string[64];

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");

  p_plugin_trusted_hash_key_create(plugin_identifier, plugin_version, key);
  count = p_plugin_trusted_hashes_remove_key(loader, key);

  nexus_version_format(plugin_version, version_string, NEXUS_SIZEOF(version_string));

  if (count != 0) {
    echo_info(loader->runtime->log_context, "revoked all %llu trusted hashes for plugin '%s@%s'", (unsigned long long)count, plugin_identifier,
              version_string);

    p_plugin_trusted_hash_revocation_log(loader, plugin_identifier, version_string);
  } else {
    echo_debug(loader->runtime->log_context, "no trusted hashes registered for plugin '%s@%s'", plugin_identifier, version_string);
  }

  return count;
}

void proteus_plugin_loader_trusted_hashes_clear(PPluginLoader *loader) {
  uint_large group_count;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");

  group_count = nexus_data_hashmap_length_get(loader->trusted_plugin_hashes);
  p_plugin_trusted_hashes_clear_internal(loader);

  if (group_count != 0) {
    echo_info(loader->runtime->log_context, "cleared trusted hash registry (%llu identifier/version combinations)", (unsigned long long)group_count);

    if (!loader->config.security_policy.require_trusted_hash) {
      echo_warning(loader->runtime->log_context, "trusted hash registry is empty and trusted hash verification is optional");
    }
  } else {
    echo_debug(loader->runtime->log_context, "trusted hash registry is already empty");
  }
}

/* ---------------------------------------------------------------------------- */
/* PLUGIN LIFECYCLE                                                             */
/* ---------------------------------------------------------------------------- */

NexusError *proteus_plugin_loader_plugin_load(PPluginLoader *loader, const NexusPath *path, PPlugin **out_plugin) {
  NexusError *error;

  PDynamicLibrary *library;
  PPlugin         *plugin;

  const void *metadata_data;
  uint_large  metadata_size;

  const void *descriptor_file_data;
  uint_large  descriptor_size;

  void *descriptor_data;

  boolean strict;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(path != NULL, "path must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_plugin != NULL, "out_plugin must not be NULL");

  *out_plugin = NULL;

  strict = loader->config.structural_validation.strict_mode || loader->config.structural_validation.pedantic_mode;

  /* --- LIBRARY CREATION --- */

  echo_debug(loader->runtime->log_context, "loading plugin from path '%s'", path->buffer);

  error = proteus_dynamic_library_create(
      loader->runtime, path, loader->config.maximum_image_size != 0U ? loader->config.maximum_image_size : PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM,
      loader->config.security_policy.allow_noexec_source, &library);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    echo_error(loader->runtime->log_context, "failed to create plugin library for path '%s'", path->buffer);
    p_plugin_error_log(loader, error);

    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  plugin = (PPlugin *)nexus_memory_allocate(NEXUS_SIZEOF(*plugin));

  plugin->owner                = loader;
  plugin->library              = library;
  plugin->library_loaded       = FALSE;
  plugin->plugin_initialized   = FALSE;
  plugin->user_data            = NULL;
  plugin->next_pending_cleanup = NULL;

  /* --- METADATA RETRIEVAL --- */

  error = proteus_dynamic_library_symbol_inspect(library, PROTEUS_PLUGIN_METADATA_SYMBOL, &metadata_data, &metadata_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    error = NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' does not have the metadata visible", path->buffer);

    goto failure;
  }

  /* --- METADATA STRUCTURAL VALIDATION --- */

  if (metadata_data == NULL || metadata_size < NEXUS_SIZEOF(ProteusPluginMetadata)) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has incomplete metadata", path->buffer);

    goto failure;
  }

  nexus_memory_bytes_copy(metadata_data, &plugin->metadata, NEXUS_SIZEOF(plugin->metadata));

  if (plugin->metadata.metadata_version != PROTEUS_METADATA_VERSION) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has unsupported metadata version", path->buffer);

    goto failure;
  }

  if (plugin->metadata.metadata_size != metadata_size) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has inconsistent metadata size", path->buffer);

    goto failure;
  }

  if (!p_plugin_string_validate(plugin->metadata.plugin_name, NEXUS_SIZEOF(plugin->metadata.plugin_name)) ||
      !p_plugin_string_validate(plugin->metadata.plugin_identifier, NEXUS_SIZEOF(plugin->metadata.plugin_identifier))) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has invalid metadata strings", path->buffer);

    goto failure;
  }

  echo_debug(loader->runtime->log_context, "inspected plugin metadata for '%s'", plugin->metadata.plugin_identifier);

  /* --- HASH VALIDATION --- */

  error = p_plugin_loader_plugin_hashes_validate(loader, plugin, metadata_data, metadata_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  /* --- ABI VALIDATION --- */

  if (plugin->metadata.proteus_abi_version != PROTEUS_ABI_VERSION) {
    error =
        NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has Proteus ABI mismatch", plugin->metadata.plugin_identifier);

    goto failure;
  }

  /* --- METADATA VALIDATION --- */

  if (strict && metadata_size != NEXUS_SIZEOF(ProteusPluginMetadata)) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has unexpected metadata size",
                                        plugin->metadata.plugin_identifier);

    goto failure;
  }

  /* --- SIGNATURE VALIDATION --- */

  error = p_plugin_loader_plugin_signature_validate(loader, plugin, metadata_data, metadata_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  /* --- DESCRIPTOR STRUCTURAL VALIDATION --- */

  error = proteus_dynamic_library_symbol_inspect(library, PROTEUS_PLUGIN_DESCRIPTOR_SYMBOL, &descriptor_file_data, &descriptor_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    error = NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' does not have the descriptor visible",
                                      plugin->metadata.plugin_identifier);

    goto failure;
  }

  if (descriptor_file_data == NULL || descriptor_size < NEXUS_SIZEOF(ProteusPluginDescriptor) ||
      (strict && descriptor_size != NEXUS_SIZEOF(ProteusPluginDescriptor))) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has invalid descriptor size",
                                        plugin->metadata.plugin_identifier);

    goto failure;
  }

  /*
  TODO:
  - Client ABI validation.
  - Client API validation.
  - Persistent publisher identity, key rotation and credential management.
  - Pedantic function schema validation.
  */

  /* --- LIBRARY LOADING --- */

  echo_debug(loader->runtime->log_context, "plugin '%s' passed pre-load validation; loading native library", plugin->metadata.plugin_identifier);

  error = proteus_dynamic_library_load(library);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    error = NEXUS_PROGRAM_ERRORS_FORWARD(error);

    goto failure;
  }

  plugin->library_loaded = TRUE;

  /* --- RUNTIME DESCRIPTOR RETRIEVAL --- */

  error = proteus_dynamic_library_symbol_get(library, PROTEUS_PLUGIN_DESCRIPTOR_SYMBOL, &descriptor_data);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    error = NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' could not resolve its runtime descriptor",
                                      plugin->metadata.plugin_identifier);

    goto failure;
  }

  if (descriptor_data == NULL) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has NULL runtime descriptor",
                                        plugin->metadata.plugin_identifier);

    goto failure;
  }

  nexus_memory_bytes_copy(descriptor_data, &plugin->descriptor, NEXUS_SIZEOF(plugin->descriptor));

  /* --- CALLBACK VALIDATION --- */

  if (plugin->descriptor.load == NULL || plugin->descriptor.unload == NULL) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has incomplete lifecycle callbacks",
                                        plugin->metadata.plugin_identifier);

    goto failure;
  }

  /* --- INITIALIZE PLUGIN --- */

  error = plugin->descriptor.load(&plugin->user_data);

  if (error == NULL || error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    error = p_plugin_callback_error_create(loader, plugin, error, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "initialization");

    goto failure;
  }

  plugin->plugin_initialized = TRUE;

  loader->plugin_count++;

  *out_plugin = plugin;

  echo_info(loader->runtime->log_context, "successfully loaded plugin '%s' (path='%s')", plugin->metadata.plugin_identifier, path->buffer);

  return NEXUS_PROGRAM_ERROR_SUCCESS();

failure:
  echo_error(loader->runtime->log_context, "plugin load failed for path '%s'", path->buffer);
  p_plugin_error_log(loader, error);

  p_plugin_loader_rollback(loader, plugin);

  return error;
}

NexusError *proteus_plugin_loader_plugin_unload(PPluginLoader *loader, PPlugin *plugin) {
  NexusError *error;
  boolean     was_active;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin != NULL, "plugin must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin->owner == loader, "plugin must belong to loader");

  was_active = plugin->plugin_initialized || plugin->library_loaded;

  /* --- DEINITIALIZE PLUGIN --- */

  if (plugin->plugin_initialized) {
    error = plugin->descriptor.unload(plugin->user_data);

    if (error == NULL || error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      echo_error(loader->runtime->log_context, "plugin '%s' failed deinitialization", plugin->metadata.plugin_identifier);

      return p_plugin_callback_error_create(loader, plugin, error, GLOBAL_PROTEUS_LIBRARY_UNLOAD_FAILURE, "deinitialization");
    }

    plugin->plugin_initialized = FALSE;
    plugin->user_data          = NULL;

    echo_debug(loader->runtime->log_context, "deinitialized plugin '%s'", plugin->metadata.plugin_identifier);
  }

  /* --- UNLOAD LIBRARY --- */

  error = p_plugin_library_unload(plugin);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    echo_error(loader->runtime->log_context, "failed to unload native library of plugin '%s'", plugin->metadata.plugin_identifier);
    p_plugin_error_log(loader, error);

    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  if (was_active) {
    echo_info(loader->runtime->log_context, "successfully unloaded plugin '%s'", plugin->metadata.plugin_identifier);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_plugin_loader_plugin_destroy(PPluginLoader *loader, PPlugin *plugin) {
  NexusError *error;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin != NULL, "plugin must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin->owner == loader, "plugin must belong to loader");

  error = proteus_plugin_loader_plugin_unload(loader, plugin);

  /* Only the native unload reports residency, after deinitialization succeeded.
     The loader takes over the cleanup so the caller is not held by it. */
  if (p_plugin_residency_check(error)) {
    plugin->next_pending_cleanup = loader->pending_cleanup;
    loader->pending_cleanup      = plugin;

    loader->plugin_count--;

    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  error = p_plugin_library_release(plugin);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    echo_error(loader->runtime->log_context, "failed to release library of plugin '%s'", plugin->metadata.plugin_identifier);
    p_plugin_error_log(loader, error);

    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  loader->plugin_count--;

  echo_debug(loader->runtime->log_context, "destroyed plugin '%s'", plugin->metadata.plugin_identifier);

  nexus_memory_deallocate(plugin);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/* ---------------------------------------------------------------------------- */
/* PLUGIN INFORMATION                                                           */
/* ---------------------------------------------------------------------------- */

ProteusPluginMetadata proteus_plugin_loader_plugin_metadata_get(PPluginLoader *loader, PPlugin *plugin) {
  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin != NULL, "plugin must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin->owner == loader, "plugin must belong to loader");

  return plugin->metadata;
}

NexusError *p_plugin_loader_plugin_integrity_hash_get(const void *library_data, uint64 library_size, const void *metadata_data,
                                                      uint_large metadata_size, byte out_digest[NEXUS_HASH_SHA256_SIZE], uint64 *out_hash_offset) {
  static const byte zero_hash[NEXUS_HASH_SHA256_SIZE] = {0};

  NexusError       *error;
  NexusHashContext *context;

  uintptr_t library_address;
  uintptr_t metadata_address;

  uint64 metadata_offset;
  uint64 field_offset;
  uint64 hash_offset;
  uint64 suffix_offset;

  NEXUS_PROGRAM_PRECONDITION(library_data != NULL, "library_data must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(metadata_data != NULL, "metadata_data must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_digest != NULL, "out_digest must not be NULL");

  /* --- METADATA LOCATION --- */

  library_address  = (uintptr_t)library_data;
  metadata_address = (uintptr_t)metadata_data;

  if (metadata_address < library_address) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Plugin metadata precedes library mapping.");
  }

  metadata_offset = (uint64)(metadata_address - library_address);

  field_offset = NEXUS_OFFSETOF(ProteusPluginMetadata, sha256_hash_integrity);

  /* --- BOUNDS VALIDATION --- */

  if (library_size > UINT_LARGE_MAX_VAL || (uint64)(size_t)library_size != library_size) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Library size exceeds supported hashing range.");
  }

  if (metadata_offset > library_size || (uint64)metadata_size > library_size - metadata_offset || field_offset > metadata_size ||
      NEXUS_HASH_SHA256_SIZE > metadata_size - field_offset) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Plugin integrity hash field exceeds valid metadata bounds.");
  }

  hash_offset   = metadata_offset + field_offset;
  suffix_offset = hash_offset + NEXUS_HASH_SHA256_SIZE;

  /* --- HASH INITIALIZATION --- */

  error = nexus_hash_context_create(NHA_SHA256, &context);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  /* --- BINARY PREFIX --- */

  error = nexus_hash_context_update(context, library_data, (uint_large)hash_offset);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  /* --- ZEROED INTEGRITY FIELD --- */

  error = nexus_hash_context_update(context, zero_hash, NEXUS_HASH_SHA256_SIZE);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  /* --- BINARY SUFFIX --- */

  error = nexus_hash_context_update(context, (const byte *)library_data + suffix_offset, (uint_large)(library_size - suffix_offset));

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  /* --- HASH FINALIZATION --- */

  error = nexus_hash_context_finalize(context, out_digest, NEXUS_HASH_SHA256_SIZE);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  if (out_hash_offset != NULL) {
    *out_hash_offset = hash_offset;
  }

cleanup:
  nexus_hash_context_destroy(context);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}
