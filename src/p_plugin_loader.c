#include <stddef.h>
#include <stdint.h>

#include <nexus.h>
#include <echo.h>

#include "../proteus.h"
#include "../proteus_plugin_api.h"
#include "./p_internal.h"

/* The words a refusal names the two sides of an interface by. */
#define P_PLUGIN_ROLE_HOST     "host"
#define P_PLUGIN_ROLE_CONSUMER "consumer"
#define P_PLUGIN_ROLE_PLUGIN   "plugin"

/*
An interface the host offers, with its copy of the host's table.
*/
typedef struct PPluginProvidedInterface {
  ProteusInterfaceDeclaration declaration;
  PPluginSchema               schema; /* Owned. */
  void                       *table;
} PPluginProvidedInterface;

/*
An interface the host expects plugins to provide.
*/
typedef struct PPluginRequiredInterface {
  ProteusInterfaceDeclaration declaration;
  PPluginSchema               schema; /* Owned. */
  ProteusVersionConstraint    constraint;
  ProteusInterfacePresence    presence;
} PPluginRequiredInterface;

/*
A host table that was bound to a plugin and is zeroed when it goes.
*/
typedef struct PPluginBinding {
  PPlugin *plugin;
  void    *table;

  ProteusInterfaceDeclaration declaration; /* The interface the host's table is. */
  PPluginSchema               schema;      /* Owned; its schema. */
} PPluginBinding;

/*
A consumer's import that a provider fills, for an interface the host never
declared. Both are handles, so it outlives the replacement of either.
*/
typedef struct PPluginConnection {
  PPlugin *provider;
  PPlugin *consumer;

  char identifier[PROTEUS_INTERFACE_IDENTIFIER_LENGTH_MAX + 1U];
} PPluginConnection;

struct PPluginLoader {
  ProteusRuntime *runtime;

  PPluginLoaderConfiguration config;
  NexusDataHashMap          *trusted_plugin_hashes; /* Owns one NexusDataList of digests per key. */

  NexusDataHashMap *trusted_plugin_signers; /* Identifier + public key -> presence. */

  NexusDataList    *allowed_dependencies; /* Owned name strings, stored as pointers. */
  NexusDataHashMap *plugin_constraints;   /* Identifier -> ProteusVersionConstraint. */

  NexusDataList *provided_interfaces; /* PPluginProvidedInterface */
  NexusDataList *required_interfaces; /* PPluginRequiredInterface */
  NexusDataList *bindings;            /* PPluginBinding */
  NexusDataList *connections;         /* PPluginConnection */

  uint_large plugin_count;

  PPlugin *pending_cleanup;
};

struct PPlugin {
  PPluginLoader   *owner;
  PDynamicLibrary *library;

  ProteusPluginMetadata  metadata;
  ProteusPluginLifecycle lifecycle;

  NexusDataList *uses;   /* PPluginContractUse */
  void *const   *tables; /* In the loaded image, one per use. */

  boolean startable; /* Admitted, and neither started nor unloaded. */
  boolean library_loaded;
  boolean plugin_initialized;
  boolean plugin_failed; /* Suspended and could not resume: only destroy is left. */

  void *user_data;

  PPlugin *next_pending_cleanup;
};

/* ---------------------------------------------------------------------------- */
/* INTERNAL                                                                     */
/* ---------------------------------------------------------------------------- */

/* Summary: TRUE when the root cause of a forwarded failure is a resident image. */
static boolean p_plugin_residency_check(const NexusError *error) {
  for (; error->code == GLOBAL_NEXUS_ERROR_FORWARD && error->contained_error != NULL; error = error->contained_error) {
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
Construct an independent, host-owned error instead, which says what the plugin's
own says, cut short where both do not fit one message.
*/
static NexusError *p_plugin_callback_error_create(PPluginLoader *loader, PPlugin *plugin, NexusError *error, NexusErrorCode code,
                                                  const char *operation) {
  static const char failed[] = "plugin '%s' failed during %s";
  static const char said[]   = "plugin '%s' failed during %s: %s";

  const NexusError *reported = error;
  char              message[NEXUS_PROGRAM_ERROR_MESSAGE_MAX_SIZE];

  if (error != NULL) {
    p_plugin_error_log(loader, error);
  }

  /* A forwarding marker has no message of its own. */
  for (;;) {
    if (reported == NULL || reported->code != GLOBAL_NEXUS_ERROR_FORWARD) {
      break;
    }

    reported = reported->contained_error;
  }

  if (reported == NULL || reported->message == NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(code, failed, plugin->metadata.plugin_identifier, operation);
  }

  (void)nexus_strings_string_format_with_truncation(message, NEXUS_SIZEOF(message), said, plugin->metadata.plugin_identifier, operation,
                                                    reported->message);

  return NEXUS_PROGRAM_ERROR_FAILURE(code, "%s", message);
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

  plugin->library_loaded = FALSE;
  plugin->tables         = NULL;
  nexus_memory_object_clear(plugin->lifecycle);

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
Summary: release a plugin record whose image is released.
*/
static void p_plugin_free(PPlugin *plugin) {
  nexus_data_list_destroy(plugin->uses);
  nexus_memory_deallocate(plugin);
}

/*
Preserve the original failure. If rollback itself fails,
retain ownership so that cleanup can be attempted again.
*/
static void p_plugin_loader_rollback(PPluginLoader *loader, PPlugin *plugin) {
  NexusError *error;

  error = p_plugin_library_release(plugin);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    echo_error(loader->runtime->log_context, "Failed to clean up a plugin image.");

    p_plugin_error_log(loader, error);

    plugin->next_pending_cleanup = loader->pending_cleanup;
    loader->pending_cleanup      = plugin;

    return;
  }

  p_plugin_free(plugin);
}

/* ---------------------------------------------------------------------------- */
/* VERSION CONSTRAINTS                                                          */
/* ---------------------------------------------------------------------------- */

/*
A plugin identifier, zero-padded to a fixed width.
*/
typedef char PPluginIdentifierKey[PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U];

/*
Summary: check an identifier and write it, zero-padded, at the start of a key.
*/
static void p_plugin_identifier_key_create(const char *plugin_identifier, PPluginIdentifierKey out_key) {
  NEXUS_PROGRAM_PRECONDITION(p_plugin_contract_string_validate(plugin_identifier, NEXUS_SIZEOF(PPluginIdentifierKey)), "Invalid plugin identifier.");

  nexus_memory_bytes_clear(out_key, NEXUS_SIZEOF(PPluginIdentifierKey));
  nexus_memory_bytes_copy(plugin_identifier, out_key, nexus_strings_string_length_get(plugin_identifier));
}

void proteus_plugin_loader_plugin_constraint_set(PPluginLoader *loader, const char *plugin_identifier, const ProteusVersionConstraint *constraint) {
  PPluginIdentifierKey key;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL && plugin_identifier != NULL && constraint != NULL, "Invalid version constraint arguments.");
  NEXUS_PROGRAM_PRECONDITION(p_version_constraint_validate(constraint), "Invalid version constraint.");

  p_plugin_identifier_key_create(plugin_identifier, key);
  nexus_data_hashmap_put(loader->plugin_constraints, key, constraint);

  echo_info(loader->runtime->log_context, "set the version constraint of plugin '%s'", plugin_identifier);
}

/*
Summary: refuse a plugin version that the constraint of its identifier excludes.
*/
static NexusError *p_plugin_loader_plugin_version_check(const PPluginLoader *loader, const PPlugin *plugin) {
  PPluginIdentifierKey     key;
  ProteusVersionConstraint constraint;
  char                     version_string[64];

  p_plugin_identifier_key_create(plugin->metadata.plugin_identifier, key);

  if (!nexus_data_hashmap_get_copy(loader->plugin_constraints, key, &constraint) ||
      p_version_constraint_check(&constraint, plugin->metadata.plugin_version)) {
    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  nexus_version_format(plugin->metadata.plugin_version, version_string, NEXUS_SIZEOF(version_string));

  return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_REJECTED_VERSION,
                                     "plugin '%s@%s' is refused: the version constraint set on the loader excludes it",
                                     plugin->metadata.plugin_identifier, version_string);
}

/* ---------------------------------------------------------------------------- */
/* LOADER                                                                       */
/* ---------------------------------------------------------------------------- */

typedef byte PPluginTrustedHashKey[PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U + NEXUS_SIZEOF(NexusSemanticVersion)];

static void p_plugin_trusted_hash_key_create(const char *plugin_identifier, NexusSemanticVersion plugin_version, PPluginTrustedHashKey out_key) {
  NEXUS_PROGRAM_PRECONDITION(plugin_identifier != NULL, "plugin_identifier must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_key != NULL, "out_key must not be NULL");

  p_plugin_identifier_key_create(plugin_identifier, (char *)out_key);
  nexus_memory_bytes_copy(&plugin_version, out_key + NEXUS_SIZEOF(PPluginIdentifierKey), NEXUS_SIZEOF(plugin_version));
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

  for (;;) {
    if (!nexus_data_hashmap_enumerator_next(&enumerator, NULL, &value)) {
      break;
    }

    nexus_memory_bytes_copy(value, (void *)&hashes, NEXUS_SIZEOF(NexusDataList *));
    nexus_data_list_destroy(hashes);
  }

  /* Structural mutation must occur only after enumeration completes. */
  nexus_data_hashmap_clear(loader->trusted_plugin_hashes);
}

static void p_plugin_trusted_hash_revocation_log(PPluginLoader *loader, const char *plugin_identifier, const char *version_string) {
  if (loader->config.security_policy.allow_unauthenticated && !loader->config.security_policy.require_trusted_hash) {
    echo_warning(loader->runtime->log_context, "plugin '%s@%s' no longer has trusted hashes; unauthenticated loads stay allowed", plugin_identifier,
                 version_string);
  }
}

/* ---------------------------------------------------------------------------- */
/* TRUSTED SIGNERS                                                               */
/* ---------------------------------------------------------------------------- */

typedef byte PPluginTrustedSignerKey[PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U + NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];

static void p_plugin_trusted_signer_key_create(const char *plugin_identifier, const byte public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE],
                                               PPluginTrustedSignerKey out_key) {
  static const byte zero_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE] = {0};

  NEXUS_PROGRAM_PRECONDITION(plugin_identifier != NULL && public_key != NULL && out_key != NULL, "Invalid signer registry key.");
  NEXUS_PROGRAM_PRECONDITION(!nexus_hash_equal_constant_time(public_key, zero_key, sizeof(zero_key)), "An all-zero public key is not a signer.");

  p_plugin_identifier_key_create(plugin_identifier, (char *)out_key);
  nexus_memory_bytes_copy(public_key, out_key + NEXUS_SIZEOF(PPluginIdentifierKey), NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE);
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
  NEXUS_PROGRAM_PRECONDITION(p_plugin_contract_string_validate(plugin_identifier, PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U),
                             "Invalid plugin identifier.");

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

  if (loader->config.security_policy.allow_unauthenticated && !loader->config.security_policy.require_signature) {
    echo_warning(loader->runtime->log_context, "unauthenticated loads are allowed; revocation alone does not deny a plugin");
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

static const char p_plugin_namespace_suffix[] = ".*";

/*
Summary: TRUE when a registration of this key covers the identifier.
Description:
  An exact registration or a ".*" namespace.
*/
static boolean p_plugin_trusted_signer_covers(const PPluginLoader *loader, const byte public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE],
                                              const char *plugin_identifier) {
  char        pattern[PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U];
  const char *dot;

  if (proteus_plugin_loader_trusted_signer_contains(loader, public_key, plugin_identifier)) {
    return TRUE;
  }

  /* A namespace needs at least one character after its dot, so the pattern is
     never longer than the identifier. */
  for (dot = nexus_strings_string_find(plugin_identifier, "."); dot != NULL && dot[1] != '\0'; dot = nexus_strings_string_find(dot + 1, ".")) {
    uint_large length = (uint_large)(dot - plugin_identifier) + 1U;

    nexus_memory_bytes_copy(plugin_identifier, pattern, length);
    pattern[length]      = '*';
    pattern[length + 1U] = '\0';

    if (proteus_plugin_loader_trusted_signer_contains(loader, public_key, pattern)) {
      return TRUE;
    }
  }

  return FALSE;
}

boolean proteus_plugin_loader_trusted_signer_identifier_covers(const char *registered, const char *plugin_identifier) {
  uint_large length;
  uint_large i;

  NEXUS_PROGRAM_PRECONDITION(registered != NULL && plugin_identifier != NULL, "Invalid signer identifiers.");

  if (nexus_strings_string_equals(registered, plugin_identifier)) {
    return TRUE;
  }

  if (!nexus_strings_string_ends_with(registered, p_plugin_namespace_suffix)) {
    return FALSE;
  }

  /* The identifier shares everything up to the dot, and goes on. */
  length = nexus_strings_string_length_get(registered) - 1U;

  for (i = 0U; i < length; i++) {
    if (plugin_identifier[i] != registered[i]) {
      return FALSE;
    }
  }

  return plugin_identifier[length] != '\0';
}

void proteus_plugin_loader_trusted_signers_clear(PPluginLoader *loader) {
  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  nexus_data_hashmap_clear(loader->trusted_plugin_signers);
  echo_info(loader->runtime->log_context, "cleared trusted plugin signer registry");

  if (loader->config.security_policy.allow_unauthenticated && !loader->config.security_policy.require_signature) {
    echo_warning(loader->runtime->log_context, "unauthenticated loads remain allowed");
  }
}

/* ---------------------------------------------------------------------------- */
/* DEPENDENCIES                                                                  */
/* ---------------------------------------------------------------------------- */

static boolean p_plugin_dependency_allowed(const PPluginLoader *loader, const char *library_name) {
  uint_large i;
  uint_large count = nexus_data_list_length_get(loader->allowed_dependencies);

  for (i = 0; i < count; i++) {
    if (nexus_strings_string_equals((const char *)nexus_data_list_pointer_at(loader->allowed_dependencies, i), library_name)) {
      return TRUE;
    }
  }

  return FALSE;
}

void proteus_plugin_loader_dependency_allow(PPluginLoader *loader, const char *library_name) {
  uint_large size;
  char      *copy;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(library_name != NULL && library_name[0] != '\0', "library_name must not be NULL or empty");

  if (p_plugin_dependency_allowed(loader, library_name)) {
    echo_debug(loader->runtime->log_context, "dependency already allowed: %s", library_name);

    return;
  }

  size = nexus_strings_string_length_get(library_name) + 1U;
  copy = (char *)nexus_memory_allocate(size);

  nexus_memory_bytes_copy(library_name, copy, size);
  (void)nexus_data_list_append_pointer(loader->allowed_dependencies, copy);

  echo_info(loader->runtime->log_context, "allowed plugin dependency: %s", library_name);
}

/*
Summary: hold the names in the image against the allowed list, before loading.
*/
static NexusError *p_plugin_loader_dependencies_check(PPluginLoader *loader, PPlugin *plugin) {
  NexusError *error;
  const char *library_name;
  uint64      cursor = 0;

  if (nexus_data_list_length_get(loader->allowed_dependencies) == 0) {
    if (!loader->config.pedantic_mode) {
      return NEXUS_PROGRAM_ERROR_SUCCESS();
    }

    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_DISALLOWED_DEPENDENCY,
                                       "plugin '%s' is refused: pedantic_mode requires a list of allowed dependencies",
                                       plugin->metadata.plugin_identifier);
  }

  for (;;) {
    error = p_dynamic_library_dependency_next(plugin->library, &cursor, &library_name);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return NEXUS_PROGRAM_ERRORS_FORWARD(error);
    }

    if (library_name == NULL) {
      return NEXUS_PROGRAM_ERROR_SUCCESS();
    }

    if (!p_plugin_dependency_allowed(loader, library_name)) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_DISALLOWED_DEPENDENCY,
                                         "plugin '%s' is refused: it needs library '%s', which is not allowed", plugin->metadata.plugin_identifier,
                                         library_name);
    }
  }
}

/*
Summary: decide from the image bytes whether the plugin may run.
Description:
  A trusted signer's signature or a trusted hash authorises it, unless the
  policy demands a particular one or allows neither.
*/
static NexusError *p_plugin_loader_plugin_authenticate(PPluginLoader *loader, PPlugin *plugin, const void *metadata_data, uint_large metadata_size) {
  NexusError            *error;
  const void            *library_data;
  uint64                 library_size;
  const void            *signature_data;
  uint_large             signature_size;
  ProteusPluginSignature record;
  PPluginTrustedHashKey  key;
  const NexusDataList   *trusted_hashes;
  boolean                signature_present = FALSE;
  boolean                signature_valid;
  boolean                signature_trusted = FALSE;
  boolean                hash_trusted      = FALSE;
  byte                   message[P_PLUGIN_SIGNATURE_MESSAGE_SIZE];
  byte                   digest[NEXUS_HASH_SHA256_SIZE];
  char                   version_string[64];
  char                   key_string[NEXUS_HASH_HEX_BUFFER_SIZE(NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE)];

  p_dynamic_library_mapped_data_get(plugin->library, &library_data, &library_size);
  nexus_version_format(plugin->metadata.plugin_version, version_string, NEXUS_SIZEOF(version_string));

  /* --- SIGNATURE --- */

  /* A record is mandatory, even for unsigned plugins; a lookup failure must
     never mean unsigned. */
  error = proteus_dynamic_library_symbol_inspect(plugin->library, PROTEUS_PLUGIN_SIGNATURE_SYMBOL, &signature_data, &signature_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "plugin '%s' has no inspectable signature record",
                                     plugin->metadata.plugin_identifier);
  }

  error = p_plugin_signature_record_read(library_data, library_size, metadata_data, metadata_size, signature_data, signature_size, &record,
                                         &signature_present);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "plugin '%s' has an invalid signature record",
                                     plugin->metadata.plugin_identifier);
  }

  if (signature_present) {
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

    signature_trusted = p_plugin_trusted_signer_covers(loader, record.public_key, plugin->metadata.plugin_identifier);
    nexus_hash_digest_format(record.public_key, NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE, key_string, sizeof(key_string));

    if (signature_trusted) {
      echo_info(loader->runtime->log_context, "plugin '%s' signature verified under authorized key %s", plugin->metadata.plugin_identifier,
                key_string);
    } else {
      echo_warning(loader->runtime->log_context, "plugin '%s' has a valid but UNTRUSTED signature under key %s", plugin->metadata.plugin_identifier,
                   key_string);
    }
  }

  /* --- TRUSTED HASH --- */

  p_plugin_trusted_hash_key_create(plugin->metadata.plugin_identifier, plugin->metadata.plugin_version, key);
  trusted_hashes = p_plugin_trusted_hashes_get(loader, key);

  if (trusted_hashes != NULL) {
    error = nexus_hash_sha256(library_data, (uint_large)library_size, digest);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' could not be hashed",
                                       plugin->metadata.plugin_identifier);
    }

    hash_trusted = p_plugin_trusted_hash_index_get(trusted_hashes, digest, NULL);
  }

  /* --- POLICY --- */

  if (loader->config.security_policy.require_signature && !signature_trusted) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_UNAUTHENTICATED,
                                       "plugin '%s@%s' is refused: a signature from a trusted signer is required", plugin->metadata.plugin_identifier,
                                       version_string);
  }

  if (loader->config.security_policy.require_trusted_hash && !hash_trusted) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_UNAUTHENTICATED, "plugin '%s@%s' is refused: a trusted hash is required",
                                       plugin->metadata.plugin_identifier, version_string);
  }

  if (!signature_trusted && !hash_trusted) {
    if (!loader->config.security_policy.allow_unauthenticated) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_UNAUTHENTICATED,
                                         "plugin '%s@%s' is refused: it has neither a trusted signature nor a trusted hash",
                                         plugin->metadata.plugin_identifier, version_string);
    }

    echo_warning(loader->runtime->log_context, "plugin '%s@%s' is admitted without authentication", plugin->metadata.plugin_identifier,
                 version_string);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

PPluginLoader *proteus_plugin_loader_create(ProteusRuntime *runtime, PPluginLoaderConfiguration config) {
  PPluginLoader         *loader;
  NexusDataHashMapConfig hashmap_cfg;
  NexusError            *error;

  NEXUS_PROGRAM_PRECONDITION(runtime != NULL, "runtime must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(!config.pedantic_mode || !config.security_policy.allow_unauthenticated,
                             "pedantic_mode cannot be combined with allow_unauthenticated");

  if (config.pedantic_mode) {
    config.strict_mode                       = TRUE;
    config.security_policy.require_signature = TRUE;
  }

  loader                         = (PPluginLoader *)nexus_memory_allocate(NEXUS_SIZEOF(*loader));
  loader->runtime                = runtime;
  loader->config                 = config;
  loader->plugin_count           = 0;
  loader->pending_cleanup        = NULL;
  loader->trusted_plugin_hashes  = NULL;
  loader->trusted_plugin_signers = NULL;
  loader->allowed_dependencies   = nexus_data_list_create(NEXUS_EFFECTIVE_POINTER_SIZE_BYTES, 4U);
  loader->plugin_constraints     = NULL;
  loader->provided_interfaces    = nexus_data_list_create(NEXUS_SIZEOF(PPluginProvidedInterface), 4U);
  loader->required_interfaces    = nexus_data_list_create(NEXUS_SIZEOF(PPluginRequiredInterface), 4U);
  loader->bindings               = nexus_data_list_create(NEXUS_SIZEOF(PPluginBinding), 4U);
  loader->connections            = nexus_data_list_create(NEXUS_SIZEOF(PPluginConnection), 4U);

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

  nexus_data_hashmap_config_initialize(&hashmap_cfg, NEXUS_SIZEOF(PPluginIdentifierKey), NEXUS_SIZEOF(ProteusVersionConstraint));
  error = nexus_data_hashmap_create(&hashmap_cfg, &loader->plugin_constraints);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    nexus_data_hashmap_destroy(loader->trusted_plugin_signers);
    nexus_data_hashmap_destroy(loader->trusted_plugin_hashes);
    nexus_memory_deallocate(loader);
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }

  echo_info(runtime->log_context,
            "Loader initialized with "
            "{strict=%s,pedantic=%s,allow_unauthenticated=%s,require_signature=%s,require_trusted_hash=%s,allow_noexec_source=%s}",
            config.strict_mode ? "TRUE" : "FALSE", config.pedantic_mode ? "TRUE" : "FALSE",
            config.security_policy.allow_unauthenticated ? "TRUE" : "FALSE", config.security_policy.require_signature ? "TRUE" : "FALSE",
            config.security_policy.require_trusted_hash ? "TRUE" : "FALSE", config.security_policy.allow_noexec_source ? "TRUE" : "FALSE");

  return loader;
}

void proteus_plugin_loader_destroy(PPluginLoader *loader) {
  uint_large i;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(loader->plugin_count == 0, "all plugins must be destroyed before destroying the loader");

  for (; loader->pending_cleanup != NULL;) {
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

    p_plugin_free(plugin);
  }

  for (i = 0; i < nexus_data_list_length_get(loader->allowed_dependencies); i++) {
    nexus_memory_deallocate(nexus_data_list_pointer_at(loader->allowed_dependencies, i));
  }

  nexus_data_list_destroy(loader->allowed_dependencies);

  for (i = 0; i < nexus_data_list_length_get(loader->provided_interfaces); i++) {
    nexus_memory_deallocate(((PPluginProvidedInterface *)nexus_data_list_at(loader->provided_interfaces, i))->table);
    p_plugin_schema_destroy(&((PPluginProvidedInterface *)nexus_data_list_at(loader->provided_interfaces, i))->schema);
  }

  for (i = 0; i < nexus_data_list_length_get(loader->required_interfaces); i++) {
    p_plugin_schema_destroy(&((PPluginRequiredInterface *)nexus_data_list_at(loader->required_interfaces, i))->schema);
  }

  nexus_data_list_destroy(loader->provided_interfaces);
  nexus_data_list_destroy(loader->required_interfaces);
  nexus_data_list_destroy(loader->bindings);
  nexus_data_list_destroy(loader->connections);
  p_plugin_trusted_hashes_clear_internal(loader);
  nexus_data_hashmap_destroy(loader->trusted_plugin_hashes);
  nexus_data_hashmap_destroy(loader->trusted_plugin_signers);
  nexus_data_hashmap_destroy(loader->plugin_constraints);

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
  NEXUS_PROGRAM_PRECONDITION(p_plugin_contract_string_validate(plugin_identifier, PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U),
                             "Invalid plugin identifier.");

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

    if (loader->config.security_policy.allow_unauthenticated && !loader->config.security_policy.require_trusted_hash) {
      echo_warning(loader->runtime->log_context, "trusted hash registry is empty and unauthenticated loads are allowed");
    }
  } else {
    echo_debug(loader->runtime->log_context, "trusted hash registry is already empty");
  }
}

/* ---------------------------------------------------------------------------- */
/* INTERFACES                                                                    */
/* ---------------------------------------------------------------------------- */

/*
A table is a context pointer followed by function pointers.
*/
static uint_large p_plugin_table_size_get(uint32 function_count) {
  return ((uint_large)function_count + 1U) * NEXUS_SIZEOF(void *);
}

/*
A table is copied no further than the functions both sides know.
*/
static void p_plugin_table_copy(const void *source, uint32 source_count, void *out_table, uint32 table_count) {
  nexus_memory_bytes_clear(out_table, p_plugin_table_size_get(table_count));
  nexus_memory_bytes_copy(source, out_table, p_plugin_table_size_get(source_count < table_count ? source_count : table_count));
}

/*
Summary: assert a host's declaration and give the schema behind it.
*/
static PPluginSchema p_plugin_declaration_schema_get(const ProteusInterfaceDeclaration *declaration) {
  PPluginSchema schema;
  boolean       schema_read;

  NEXUS_PROGRAM_PRECONDITION(declaration != NULL, "declaration must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(declaration->function_count <= PROTEUS_INTERFACE_FUNCTIONS_MAXIMUM &&
                                 p_plugin_contract_string_validate(declaration->identifier, NEXUS_SIZEOF(declaration->identifier)),
                             "Invalid interface declaration.");
  /* Read outside the assertion, which release builds compile away. */
  schema_read = p_plugin_schema_read(declaration, declaration->record_size, declaration->function_count, &schema);
  NEXUS_PROGRAM_PRECONDITION(schema_read, "Invalid interface schema.");
  (void)schema_read;

  return schema;
}

static PPluginProvidedInterface *p_plugin_provided_find(const PPluginLoader *loader, const char *identifier) {
  uint_large i;

  for (i = 0; i < nexus_data_list_length_get(loader->provided_interfaces); i++) {
    PPluginProvidedInterface *provided = (PPluginProvidedInterface *)nexus_data_list_at(loader->provided_interfaces, i);

    if (nexus_strings_string_equals(provided->declaration.identifier, identifier)) {
      return provided;
    }
  }

  return NULL;
}

static PPluginRequiredInterface *p_plugin_required_find(const PPluginLoader *loader, const char *identifier) {
  uint_large i;

  for (i = 0; i < nexus_data_list_length_get(loader->required_interfaces); i++) {
    PPluginRequiredInterface *required = (PPluginRequiredInterface *)nexus_data_list_at(loader->required_interfaces, i);

    if (nexus_strings_string_equals(required->declaration.identifier, identifier)) {
      return required;
    }
  }

  return NULL;
}

/*
Summary: the plugin's use of an interface in one direction, or NULL.
Params: out_index  optional out; the index of its table
*/
static const PPluginContractUse *p_plugin_use_find(const PPlugin *plugin, ProteusInterfaceDirection direction, const char *identifier,
                                                   uint_large *out_index) {
  uint_large i;

  for (i = 0; i < nexus_data_list_length_get(plugin->uses); i++) {
    const PPluginContractUse *use = (const PPluginContractUse *)nexus_data_list_at_const(plugin->uses, i);

    if (use->direction == direction && nexus_strings_string_equals(use->declaration.identifier, identifier)) {
      if (out_index != NULL) {
        *out_index = i;
      }

      return use;
    }
  }

  return NULL;
}

/*
Summary: what pedantic_mode requires of one schema, host's or plugin's.
*/
static NexusError *p_plugin_schema_pedantic_check(const PPlugin *plugin, const char *identifier, const PPluginSchema *schema, const char *owner) {
  char spelling[PROTEUS_SCHEMA_TEXT_CAPACITY];

  if (schema->entries == NULL || !schema->functions) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_MISSING_SCHEMA,
                                       "plugin '%s' is refused: pedantic_mode requires the %s's schema of interface '%s'",
                                       plugin->metadata.plugin_identifier, owner, identifier);
  }

  if (!p_plugin_schema_coverage_check(schema, spelling)) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_MISSING_SCHEMA,
                                       "plugin '%s' is refused: pedantic_mode requires type '%s' in the %s's type list of interface '%s'",
                                       plugin->metadata.plugin_identifier, spelling, owner, identifier);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/*
Summary: hold the other side's schema against the plugin's; pedantic needs both.
*/
static NexusError *p_plugin_schema_check(const PPluginLoader *loader, const PPlugin *plugin, const PPluginContractUse *use, const char *other,
                                         const PPluginSchema *other_schema, uint32 other_function_count) {
  char   name[PROTEUS_SCHEMA_TEXT_CAPACITY];
  uint32 count = other_function_count < use->declaration.function_count ? other_function_count : use->declaration.function_count;

  if (loader->config.pedantic_mode) {
    NexusError *error = p_plugin_schema_pedantic_check(plugin, use->declaration.identifier, other_schema, other);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return error;
    }
  }

  if (other_schema->entries == NULL || use->schema.entries == NULL || p_plugin_schema_match(other_schema, &use->schema, count, name)) {
    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH,
                                     "plugin '%s' is refused: the %s declares '%s' of interface '%s' differently", plugin->metadata.plugin_identifier,
                                     other, name, use->declaration.identifier);
}

/*
Summary: the side whose schema is held against a plugin's use.
Fields:
  name            what a refusal calls it
  schema          read only when the offered declaration is accepted
  function_count  of that schema's declaration
*/
typedef struct PPluginOtherSide {
  const char          *name;
  const PPluginSchema *schema;
  uint32               function_count;
} PPluginOtherSide;

/*
Summary: hold one interface between its two sides: presence, version, schema.
Params:
  use                  the plugin's use, or NULL when it has none
  offered              the declaration of the side that offers it, or NULL
  other                the side whose schema is held against the plugin's use
Errors: success also when an optional interface is absent or unacceptable.
*/
static NexusError *p_plugin_loader_interface_check(const PPluginLoader *loader, const PPlugin *plugin, const char *identifier,
                                                   const PPluginContractUse *use, const ProteusInterfaceDeclaration *offered,
                                                   const ProteusVersionConstraint *constraint, ProteusInterfacePresence presence,
                                                   const char *requirer, PPluginOtherSide other) {
  char version_string[64];

  if (offered != NULL && p_version_constraint_check(constraint, offered->version)) {
    /* Without a use there is nothing of the plugin's to compare. */
    return use != NULL ? p_plugin_schema_check(loader, plugin, use, other.name, other.schema, other.function_count) : NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  if (presence == PROTEUS_OPTIONAL) {
    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  if (offered == NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE,
                                       "plugin '%s' is refused: interface '%s', which the %s requires, is not provided",
                                       plugin->metadata.plugin_identifier, identifier, requirer);
  }

  nexus_version_format(offered->version, version_string, NEXUS_SIZEOF(version_string));

  return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE,
                                     "plugin '%s' is refused: the %s does not accept version %s of interface '%s'",
                                     plugin->metadata.plugin_identifier, requirer, version_string, identifier);
}

/*
Summary: hold a plugin's export against the host's requirement and table.
*/
static NexusError *p_plugin_loader_export_check(const PPluginLoader *loader, const PPlugin *plugin, const PPluginRequiredInterface *required,
                                                const PPluginSchema *table_schema, uint32 table_function_count) {
  const char               *identifier = required->declaration.identifier;
  const PPluginContractUse *use        = p_plugin_use_find(plugin, PROTEUS_INTERFACE_PROVIDES, identifier, NULL);
  PPluginOtherSide          host;

  host.name           = P_PLUGIN_ROLE_HOST;
  host.schema         = table_schema;
  host.function_count = table_function_count;

  return p_plugin_loader_interface_check(loader, plugin, identifier, use, use != NULL ? &use->declaration : NULL, &required->constraint,
                                         required->presence, P_PLUGIN_ROLE_HOST, host);
}

/*
Summary: hold a provider's export against a consumer's requirement of it.
*/
static NexusError *p_plugin_loader_connection_check(const PPluginLoader *loader, const PPlugin *provider, const PPluginContractUse *use) {
  const char               *identifier = use->declaration.identifier;
  const PPluginContractUse *offer      = p_plugin_use_find(provider, PROTEUS_INTERFACE_PROVIDES, identifier, NULL);
  PPluginOtherSide          consumer;

  consumer.name           = P_PLUGIN_ROLE_CONSUMER;
  consumer.schema         = &use->schema;
  consumer.function_count = use->declaration.function_count;

  return p_plugin_loader_interface_check(loader, provider, identifier, offer, offer != NULL ? &offer->declaration : NULL, &use->constraint,
                                         use->presence, P_PLUGIN_ROLE_CONSUMER, consumer);
}

/*
Summary: the connection that fills a consumer's import, or NULL.
Params: consumer  may be NULL, which has none
*/
static PPluginConnection *p_plugin_connection_find(const PPluginLoader *loader, const PPlugin *consumer, const char *identifier) {
  uint_large i;

  for (i = 0; i < nexus_data_list_length_get(loader->connections); i++) {
    PPluginConnection *connection = (PPluginConnection *)nexus_data_list_at(loader->connections, i);

    if (connection->consumer == consumer && nexus_strings_string_equals(connection->identifier, identifier)) {
      return connection;
    }
  }

  return NULL;
}

/*
Summary: zero a table, then copy what the plugin provides and the constraint accepts.
Description:
  The table is a host's, or the import of a connected consumer.
*/
static void p_plugin_loader_table_fill(const PPlugin *plugin, const ProteusInterfaceDeclaration *declaration,
                                       const ProteusVersionConstraint *constraint, void *out_table) {
  uint_large                index;
  const PPluginContractUse *use = p_plugin_use_find(plugin, PROTEUS_INTERFACE_PROVIDES, declaration->identifier, &index);

  if (use == NULL || !p_version_constraint_check(constraint, use->declaration.version)) {
    nexus_memory_bytes_clear(out_table, p_plugin_table_size_get(declaration->function_count));

    return;
  }

  p_plugin_table_copy(plugin->tables[index], use->declaration.function_count, out_table, declaration->function_count);
}

/*
Summary: check both sides' requirements before the image is loaded.
Params:
  connected            the handle whose connections serve the plugin, or NULL
  unoffered_deferred  TRUE leaves out a required interface that the host does
    not offer, for a later check to decide
*/
static NexusError *p_plugin_loader_interfaces_check(const PPluginLoader *loader, const PPlugin *plugin, const PPlugin *connected,
                                                    boolean unoffered_deferred) {
  NexusError *error;
  uint_large  i;

  for (i = 0; i < nexus_data_list_length_get(plugin->uses); i++) {
    const PPluginContractUse       *use = (const PPluginContractUse *)nexus_data_list_at_const(plugin->uses, i);
    const PPluginProvidedInterface *provided;
    const PPluginConnection        *connection;
    PPluginOtherSide                host;

    /* Every declaration of the plugin, used by this host or not. */
    if (loader->config.pedantic_mode) {
      error = p_plugin_schema_pedantic_check(plugin, use->declaration.identifier, &use->schema, P_PLUGIN_ROLE_PLUGIN);

      if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
        return error;
      }
    }

    if (use->direction != PROTEUS_INTERFACE_REQUIRES) {
      continue;
    }

    connection = p_plugin_connection_find(loader, connected, use->declaration.identifier);

    if (connection != NULL) {
      error = p_plugin_loader_connection_check(loader, connection->provider, use);

      if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
        return error;
      }

      continue;
    }

    provided = p_plugin_provided_find(loader, use->declaration.identifier);

    if (provided == NULL && unoffered_deferred) {
      continue;
    }

    host.name           = P_PLUGIN_ROLE_HOST;
    host.schema         = provided != NULL ? &provided->schema : NULL;
    host.function_count = provided != NULL ? provided->declaration.function_count : 0U;
    error = p_plugin_loader_interface_check(loader, plugin, use->declaration.identifier, use, provided != NULL ? &provided->declaration : NULL,
                                            &use->constraint, use->presence, P_PLUGIN_ROLE_PLUGIN, host);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return error;
    }
  }

  for (i = 0; i < nexus_data_list_length_get(loader->required_interfaces); i++) {
    const PPluginRequiredInterface *required = (const PPluginRequiredInterface *)nexus_data_list_at_const(loader->required_interfaces, i);

    error = p_plugin_loader_export_check(loader, plugin, required, &required->schema, required->declaration.function_count);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return error;
    }
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/*
Summary: fill the loaded plugin's imports; what nothing serves stays NULL.
Params: connected  the handle whose connections serve the plugin, or NULL
*/
static void p_plugin_loader_imports_fill(const PPluginLoader *loader, PPlugin *plugin, const PPlugin *connected) {
  uint_large i;

  for (i = 0; i < nexus_data_list_length_get(plugin->uses); i++) {
    const PPluginContractUse       *use = (const PPluginContractUse *)nexus_data_list_at_const(plugin->uses, i);
    const PPluginProvidedInterface *provided;
    const PPluginConnection        *connection;

    if (use->direction != PROTEUS_INTERFACE_REQUIRES) {
      continue;
    }

    connection = p_plugin_connection_find(loader, connected, use->declaration.identifier);

    if (connection != NULL) {
      p_plugin_loader_table_fill(connection->provider, &use->declaration, &use->constraint, plugin->tables[i]);

      continue;
    }

    provided = p_plugin_provided_find(loader, use->declaration.identifier);

    if (provided == NULL || !p_version_constraint_check(&use->constraint, provided->declaration.version)) {
      nexus_memory_bytes_clear(plugin->tables[i], p_plugin_table_size_get(use->declaration.function_count));
      echo_debug(loader->runtime->log_context, "optional interface '%s' is absent for plugin '%s'", use->declaration.identifier,
                 plugin->metadata.plugin_identifier);

      continue;
    }

    p_plugin_table_copy(provided->table, provided->declaration.function_count, plugin->tables[i], use->declaration.function_count);
  }
}

/*
Summary: zero a connected consumer's import. Its table exists once it is loaded.
*/
static void p_plugin_connection_table_clear(const PPluginConnection *connection) {
  uint_large                index;
  const PPluginContractUse *use = p_plugin_use_find(connection->consumer, PROTEUS_INTERFACE_REQUIRES, connection->identifier, &index);

  if (use != NULL && connection->consumer->tables != NULL) {
    nexus_memory_bytes_clear(connection->consumer->tables[index], p_plugin_table_size_get(use->declaration.function_count));
  }
}

/*
Summary: forget the connections that fill a plugin's imports, leaving its tables.
Params: kept_declared  TRUE keeps those of an interface the plugin still requires
*/
static void p_plugin_loader_imports_disconnect(PPluginLoader *loader, const PPlugin *consumer, boolean kept_declared) {
  uint_large i;

  /* Backwards, so that a removal leaves the indices still to visit in place. */
  for (i = nexus_data_list_length_get(loader->connections); i > 0U; i--) {
    const PPluginConnection *connection = (const PPluginConnection *)nexus_data_list_at_const(loader->connections, i - 1U);

    if (connection->consumer == consumer &&
        !(kept_declared && p_plugin_use_find(consumer, PROTEUS_INTERFACE_REQUIRES, connection->identifier, NULL) != NULL)) {
      nexus_data_list_remove(loader->connections, i - 1U, NULL);
    }
  }
}

/*
Summary: zero and forget the host tables bound to a plugin, and the imports of
  the plugins connected to it.
*/
static void p_plugin_loader_bindings_clear(PPluginLoader *loader, const PPlugin *plugin) {
  uint_large i;

  /* Backwards, so that a removal leaves the indices still to visit in place. */
  for (i = nexus_data_list_length_get(loader->bindings); i > 0U; i--) {
    PPluginBinding *binding = (PPluginBinding *)nexus_data_list_at(loader->bindings, i - 1U);

    if (binding->plugin == plugin) {
      nexus_memory_bytes_clear(binding->table, p_plugin_table_size_get(binding->declaration.function_count));
      p_plugin_schema_destroy(&binding->schema);
      nexus_data_list_remove(loader->bindings, i - 1U, NULL);
    }
  }

  for (i = nexus_data_list_length_get(loader->connections); i > 0U; i--) {
    const PPluginConnection *connection = (const PPluginConnection *)nexus_data_list_at_const(loader->connections, i - 1U);

    if (connection->provider == plugin) {
      p_plugin_connection_table_clear(connection);
      nexus_data_list_remove(loader->connections, i - 1U, NULL);
    }
  }
}

/* Summary: frees what an offer copied. */
static void p_plugin_provided_release(PPluginProvidedInterface *provided) {
  nexus_memory_deallocate(provided->table);
  p_plugin_schema_destroy(&provided->schema);
}

void proteus_plugin_loader_interface_provide(PPluginLoader *loader, const ProteusInterfaceDeclaration *declaration, const void *table) {
  PPluginProvidedInterface *provided;
  PPluginProvidedInterface  added;
  PPluginSchema             schema;
  void                     *copy;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL && table != NULL, "Invalid interface arguments.");
  schema = p_plugin_declaration_schema_get(declaration);

  copy = nexus_memory_allocate(p_plugin_table_size_get(declaration->function_count));
  nexus_memory_bytes_copy(table, copy, p_plugin_table_size_get(declaration->function_count));
  provided = p_plugin_provided_find(loader, declaration->identifier);

  if (provided != NULL) {
    p_plugin_provided_release(provided);
    provided->declaration = *declaration;
    provided->schema      = p_plugin_schema_copy(&schema);
    provided->table       = copy;
  } else {
    added.declaration = *declaration;
    added.schema      = p_plugin_schema_copy(&schema);
    added.table       = copy;
    (void)nexus_data_list_append(loader->provided_interfaces, &added);
  }

  echo_info(loader->runtime->log_context, "providing interface '%s'", declaration->identifier);
}

boolean proteus_plugin_loader_interface_is_offered(const PPluginLoader *loader, const char *interface_identifier) {
  NEXUS_PROGRAM_PRECONDITION(loader != NULL && interface_identifier != NULL && interface_identifier[0] != '\0', "Invalid interface arguments.");

  return p_plugin_provided_find(loader, interface_identifier) != NULL;
}

boolean proteus_plugin_loader_interface_withdraw(PPluginLoader *loader, const char *interface_identifier) {
  static const char withdrawn[] = "withdrew interface '%s'";

  PPluginProvidedInterface *provided;
  uint_large                index;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL && interface_identifier != NULL && interface_identifier[0] != '\0', "Invalid interface arguments.");

  provided = p_plugin_provided_find(loader, interface_identifier);

  if (provided == NULL) {
    return FALSE;
  }

  index = (uint_large)(provided - (PPluginProvidedInterface *)nexus_data_list_at(loader->provided_interfaces, 0U));
  p_plugin_provided_release(provided);
  nexus_data_list_remove(loader->provided_interfaces, index, NULL);
  echo_info(loader->runtime->log_context, withdrawn, interface_identifier);

  return TRUE;
}

void proteus_plugin_loader_interface_require(PPluginLoader *loader, const ProteusInterfaceDeclaration *declaration,
                                             const ProteusVersionConstraint *constraint, ProteusInterfacePresence presence) {
  PPluginRequiredInterface *required;
  PPluginRequiredInterface  added;
  PPluginSchema             schema;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(presence == PROTEUS_REQUIRED || presence == PROTEUS_OPTIONAL, "Unknown interface presence.");
  schema = p_plugin_declaration_schema_get(declaration);

  nexus_memory_object_clear(added);
  added.declaration = *declaration;
  added.presence    = presence;

  if (constraint != NULL) {
    NEXUS_PROGRAM_PRECONDITION(p_version_constraint_validate(constraint), "Invalid version constraint.");
    added.constraint = *constraint;
  } else {
    added.constraint.form    = PVF_COMPATIBLE;
    added.constraint.minimum = declaration->version;
  }

  added.schema = p_plugin_schema_copy(&schema);
  required     = p_plugin_required_find(loader, declaration->identifier);

  if (required != NULL) {
    p_plugin_schema_destroy(&required->schema);
    *required = added;
  } else {
    (void)nexus_data_list_append(loader->required_interfaces, &added);
  }

  echo_info(loader->runtime->log_context, "requiring interface '%s'", declaration->identifier);
}

NexusError *proteus_plugin_loader_plugin_bind(PPluginLoader *loader, PPlugin *plugin, const ProteusInterfaceDeclaration *declaration,
                                              void *out_table) {
  const PPluginRequiredInterface *required;
  PPluginBinding                  binding;
  PPluginSchema                   schema;
  NexusError                     *error;
  uint_large                      i;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL && plugin != NULL && out_table != NULL, "Invalid binding arguments.");
  NEXUS_PROGRAM_PRECONDITION(plugin->owner == loader, "plugin must belong to loader");
  NEXUS_PROGRAM_PRECONDITION(plugin->plugin_initialized && !plugin->plugin_failed, "plugin must be loaded and not failed");
  schema = p_plugin_declaration_schema_get(declaration);

  required = p_plugin_required_find(loader, declaration->identifier);
  NEXUS_PROGRAM_PRECONDITION(required != NULL, "An interface is required before it is bound.");

  binding.plugin      = plugin;
  binding.table       = out_table;
  binding.declaration = *declaration;
  nexus_memory_bytes_clear(out_table, p_plugin_table_size_get(declaration->function_count));

  /* The declaration of the table being filled need not be the required one. */
  error = p_plugin_loader_export_check(loader, plugin, required, &schema, declaration->function_count);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    p_plugin_error_log(loader, error);

    return error;
  }

  p_plugin_loader_table_fill(plugin, declaration, &required->constraint, out_table);
  /* A replacement holds its successor to this schema too. */
  binding.schema = p_plugin_schema_copy(&schema);

  /* A table has one plugin: binding it again moves it. */
  for (i = 0; i < nexus_data_list_length_get(loader->bindings); i++) {
    PPluginBinding *earlier = (PPluginBinding *)nexus_data_list_at(loader->bindings, i);

    if (earlier->table == out_table) {
      p_plugin_schema_destroy(&earlier->schema);
      *earlier = binding;

      return NEXUS_PROGRAM_ERROR_SUCCESS();
    }
  }

  (void)nexus_data_list_append(loader->bindings, &binding);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/*
Summary: hold a successor to the declarations of the bound tables and of the
  connected consumers.
Description:
  Those of the plugin it replaces. A bound table may be of a later minor version
  than the host requires.
*/
static NexusError *p_plugin_loader_bindings_check(const PPluginLoader *loader, const PPlugin *predecessor, const PPlugin *successor) {
  NexusError *error;
  uint_large  i;

  for (i = 0; i < nexus_data_list_length_get(loader->bindings); i++) {
    const PPluginBinding *binding = (const PPluginBinding *)nexus_data_list_at_const(loader->bindings, i);

    if (binding->plugin != predecessor) {
      continue;
    }

    error = p_plugin_loader_export_check(loader, successor, p_plugin_required_find(loader, binding->declaration.identifier), &binding->schema,
                                         binding->declaration.function_count);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return error;
    }
  }

  for (i = 0; i < nexus_data_list_length_get(loader->connections); i++) {
    const PPluginConnection *connection = (const PPluginConnection *)nexus_data_list_at_const(loader->connections, i);

    if (connection->provider != predecessor) {
      continue;
    }

    error = p_plugin_loader_connection_check(loader, successor,
                                             p_plugin_use_find(connection->consumer, PROTEUS_INTERFACE_REQUIRES, connection->identifier, NULL));

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return error;
    }
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/* ---------------------------------------------------------------------------- */
/* PLUGIN LIFECYCLE                                                             */
/* ---------------------------------------------------------------------------- */

/*
Summary: refuse an image that is not the running plugin's to take over.
*/
static NexusError *p_plugin_loader_successor_check(const PPluginLoader *loader, const PPlugin *predecessor, const PPlugin *plugin) {
  char version_string[64];

  if (!nexus_strings_string_equals(plugin->metadata.plugin_identifier, predecessor->metadata.plugin_identifier)) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_REPLACEMENT_REFUSED, "plugin '%s' cannot replace plugin '%s'",
                                       plugin->metadata.plugin_identifier, predecessor->metadata.plugin_identifier);
  }

  if (plugin->metadata.plugin_version < predecessor->metadata.plugin_version && !loader->config.security_policy.allow_downgrade) {
    nexus_version_format(plugin->metadata.plugin_version, version_string, NEXUS_SIZEOF(version_string));

    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_REJECTED_VERSION,
                                       "plugin '%s@%s' is refused: it is older than the version it would replace", plugin->metadata.plugin_identifier,
                                       version_string);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/*
Summary: capture an image and check all that its bytes can tell. None of its
code runs.
Params:
  predecessor          the running plugin the image is to replace, or NULL
  unoffered_deferred  as for p_plugin_loader_interfaces_check
*/
/*
Summary: NULL digest, or one the captured image has, is success. The check comes
  before anything interprets the image.
*/
static NexusError *p_plugin_image_digest_check(const PDynamicLibrary *library, const NexusPath *path, const byte *required_digest) {
  static const char unhashed[] = "the image at '%s' could not be hashed";
  static const char differs[]  = "the image at '%s' does not have the required SHA-256";

  const void *data;
  uint64      size;
  byte        digest[NEXUS_HASH_SHA256_SIZE];
  NexusError *error;

  if (required_digest == NULL) {
    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  p_dynamic_library_mapped_data_get(library, &data, &size);
  error = nexus_hash_sha256(data, (uint_large)size, digest);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, unhashed, path->buffer);
  }

  if (!nexus_memory_bytes_equal(digest, required_digest, NEXUS_SIZEOF(digest))) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_DIGEST_MISMATCH, differs, path->buffer);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *p_plugin_loader_image_admit(PPluginLoader *loader, const NexusPath *path, const byte *required_digest, const PPlugin *predecessor,
                                               boolean unoffered_deferred, PPlugin **out_plugin) {
  NexusError *error;

  PDynamicLibrary *library;
  PPlugin         *plugin;

  const void *metadata_data;
  uint_large  metadata_size;

  const void *descriptor_file_data;
  uint_large  descriptor_size;

  boolean strict;

  *out_plugin = NULL;

  strict = loader->config.strict_mode;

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

  error = p_plugin_image_digest_check(library, path, required_digest);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NexusError *released;

    p_plugin_error_log(loader, error);
    released = proteus_dynamic_library_destroy(library);

    if (released->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      p_plugin_error_log(loader, released);
    }

    return error;
  }

  plugin = (PPlugin *)nexus_memory_allocate(NEXUS_SIZEOF(*plugin));

  plugin->owner                = loader;
  plugin->library              = library;
  plugin->startable            = FALSE;
  plugin->library_loaded       = FALSE;
  plugin->plugin_initialized   = FALSE;
  plugin->plugin_failed        = FALSE;
  plugin->user_data            = NULL;
  plugin->next_pending_cleanup = NULL;
  plugin->uses                 = NULL;
  plugin->tables               = NULL;
  nexus_memory_object_clear(plugin->lifecycle);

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

  if (!p_plugin_contract_string_validate(plugin->metadata.plugin_name, NEXUS_SIZEOF(plugin->metadata.plugin_name)) ||
      !p_plugin_contract_string_validate(plugin->metadata.plugin_identifier, NEXUS_SIZEOF(plugin->metadata.plugin_identifier))) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has invalid metadata strings", path->buffer);

    goto failure;
  }

  echo_debug(loader->runtime->log_context, "inspected plugin metadata for '%s'", plugin->metadata.plugin_identifier);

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

  /* --- AUTHENTICATION --- */

  error = p_plugin_loader_plugin_authenticate(loader, plugin, metadata_data, metadata_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  /* --- VERSION CONSTRAINT --- */

  error = p_plugin_loader_plugin_version_check(loader, plugin);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  /* --- REPLACEMENT --- */

  if (predecessor != NULL) {
    error = p_plugin_loader_successor_check(loader, predecessor, plugin);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      goto failure;
    }
  }

  /* --- DEPENDENCIES --- */

  error = p_plugin_loader_dependencies_check(loader, plugin);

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

  /* --- INTERFACE CONTRACTS --- */

  error = p_plugin_contract_read(library, &plugin->uses);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  error = p_plugin_loader_interfaces_check(loader, plugin, predecessor, unoffered_deferred);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  /*
  TODO:
  - Persistent publisher identity, key rotation and credential management.
  */

  *out_plugin = plugin;

  return NEXUS_PROGRAM_ERROR_SUCCESS();

failure:
  echo_error(loader->runtime->log_context, "plugin load failed for path '%s'", path->buffer);
  p_plugin_error_log(loader, error);

  p_plugin_loader_rollback(loader, plugin);

  return error;
}

/*
Summary: give an admitted image to the native loader and fill its imports. The
plugin's lifecycle is not entered. A failure leaves the cleanup to the caller.
Params: connected  as for p_plugin_loader_imports_fill
*/
static NexusError *p_plugin_loader_image_load(PPluginLoader *loader, PPlugin *plugin, const PPlugin *connected) {
  NexusError *error;

  void                   *descriptor_data;
  ProteusPluginDescriptor descriptor;

  /* --- LIBRARY LOADING --- */

  echo_debug(loader->runtime->log_context, "plugin '%s' passed pre-load validation; loading native library", plugin->metadata.plugin_identifier);

  error = proteus_dynamic_library_load(plugin->library);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  plugin->library_loaded = TRUE;

  /* --- RUNTIME DESCRIPTOR RETRIEVAL --- */

  error = proteus_dynamic_library_symbol_get(plugin->library, PROTEUS_PLUGIN_DESCRIPTOR_SYMBOL, &descriptor_data);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' could not resolve its runtime descriptor",
                                     plugin->metadata.plugin_identifier);
  }

  if (descriptor_data == NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has NULL runtime descriptor",
                                       plugin->metadata.plugin_identifier);
  }

  nexus_memory_bytes_copy(descriptor_data, &descriptor, NEXUS_SIZEOF(descriptor));

  /* --- CALLBACK AND TABLE VALIDATION --- */

  if (descriptor.lifecycle == NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has no lifecycle", plugin->metadata.plugin_identifier);
  }

  plugin->lifecycle = *descriptor.lifecycle;

  if ((plugin->lifecycle.suspend == NULL) != (plugin->lifecycle.resume == NULL)) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' has incomplete lifecycle callbacks",
                                       plugin->metadata.plugin_identifier);
  }

  if (descriptor.table_count != nexus_data_list_length_get(plugin->uses) || descriptor.tables == NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_CONTRACT, "plugin '%s' has tables that do not match its interfaces",
                                       plugin->metadata.plugin_identifier);
  }

  plugin->tables = descriptor.tables;
  p_plugin_loader_imports_fill(loader, plugin, connected);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/*
Summary: admit an image and load it. The plugin's lifecycle has not been entered
yet.
Params:
  predecessor  the running plugin the image is to replace, or NULL
*/
static NexusError *p_plugin_loader_plugin_open(PPluginLoader *loader, const NexusPath *path, const PPlugin *predecessor, PPlugin **out_plugin) {
  NexusError *error;
  PPlugin    *plugin;

  *out_plugin = NULL;

  error = p_plugin_loader_image_admit(loader, path, NULL, predecessor, FALSE, &plugin);

  if (plugin == NULL) {
    return error;
  }

  error = p_plugin_loader_image_load(loader, plugin, predecessor);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    echo_error(loader->runtime->log_context, "plugin load failed for path '%s'", path->buffer);
    p_plugin_error_log(loader, error);
    p_plugin_loader_rollback(loader, plugin);

    return error;
  }

  *out_plugin = plugin;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/*
Summary: enter the lifecycle of a loaded image, with no state to carry over.
*/
static NexusError *p_plugin_loader_lifecycle_load(PPluginLoader *loader, PPlugin *plugin) {
  NexusError *error = NEXUS_PROGRAM_ERROR_SUCCESS();

  if (plugin->lifecycle.load != NULL) {
    error = plugin->lifecycle.load(NULL, &plugin->user_data);
  }

  if (error == NULL || error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return p_plugin_callback_error_create(loader, plugin, error, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "initialization");
  }

  plugin->plugin_initialized = TRUE;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_plugin_loader_plugin_load(PPluginLoader *loader, const NexusPath *path, PPlugin **out_plugin) {
  NexusError *error;
  PPlugin    *plugin;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(path != NULL, "path must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_plugin != NULL, "out_plugin must not be NULL");

  *out_plugin = NULL;

  error = p_plugin_loader_plugin_open(loader, path, NULL, &plugin);

  if (plugin == NULL) {
    return error;
  }

  /* --- INITIALIZE PLUGIN --- */

  error = p_plugin_loader_lifecycle_load(loader, plugin);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    echo_error(loader->runtime->log_context, "plugin load failed for path '%s'", path->buffer);
    p_plugin_error_log(loader, error);
    p_plugin_loader_rollback(loader, plugin);

    return error;
  }

  loader->plugin_count++;

  *out_plugin = plugin;

  echo_info(loader->runtime->log_context, "successfully loaded plugin '%s' (path='%s')", plugin->metadata.plugin_identifier, path->buffer);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/* Summary: admits for the host, which starts the plugin later. */
static NexusError *p_plugin_loader_admission_create(PPluginLoader *loader, const NexusPath *path, const byte *required_digest, PPlugin **out_plugin) {
  NexusError *error;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(path != NULL, "path must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_plugin != NULL, "out_plugin must not be NULL");

  error = p_plugin_loader_image_admit(loader, path, required_digest, NULL, TRUE, out_plugin);

  if (*out_plugin == NULL) {
    return error;
  }

  (*out_plugin)->startable = TRUE;
  loader->plugin_count++;

  echo_info(loader->runtime->log_context, "admitted plugin '%s' (path='%s')", (*out_plugin)->metadata.plugin_identifier, path->buffer);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_plugin_loader_plugin_admit(PPluginLoader *loader, const NexusPath *path, PPlugin **out_plugin) {
  return p_plugin_loader_admission_create(loader, path, NULL, out_plugin);
}

NexusError *proteus_plugin_loader_plugin_admit_digest(PPluginLoader *loader, const NexusPath *path, const byte sha256[NEXUS_HASH_SHA256_SIZE],
                                                      PPlugin **out_plugin) {
  NEXUS_PROGRAM_PRECONDITION(sha256 != NULL, "sha256 must not be NULL");

  return p_plugin_loader_admission_create(loader, path, sha256, out_plugin);
}

NexusError *proteus_plugin_loader_plugin_start(PPluginLoader *loader, PPlugin *plugin) {
  NexusError *error;
  NexusError *cleanup_error;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL && plugin != NULL, "Invalid start arguments.");
  NEXUS_PROGRAM_PRECONDITION(plugin->owner == loader, "plugin must belong to loader");
  NEXUS_PROGRAM_PRECONDITION(plugin->startable, "plugin must be admitted, and neither started nor unloaded");

  plugin->startable = FALSE;

  /* The imports are filled from what serves them now. */
  error = p_plugin_loader_interfaces_check(loader, plugin, plugin, FALSE);

  if (error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    error = p_plugin_loader_image_load(loader, plugin, plugin);
  }

  if (error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    error = p_plugin_loader_lifecycle_load(loader, plugin);
  }

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    echo_error(loader->runtime->log_context, "failed to start plugin '%s'", plugin->metadata.plugin_identifier);
    p_plugin_error_log(loader, error);

    /* The handle stays the caller's, so only the native image goes. */
    plugin->user_data = NULL;
    p_plugin_loader_imports_disconnect(loader, plugin, FALSE);
    cleanup_error = p_plugin_library_unload(plugin);

    if (cleanup_error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      p_plugin_error_log(loader, cleanup_error);
    }

    return error;
  }

  echo_info(loader->runtime->log_context, "successfully started plugin '%s'", plugin->metadata.plugin_identifier);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_plugin_loader_plugin_connect(PPluginLoader *loader, PPlugin *provider, PPlugin *consumer, const char *interface_identifier) {
  const PPluginContractUse *use;
  PPluginConnection        *earlier;
  PPluginConnection         connection;
  NexusError               *error;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL && provider != NULL && consumer != NULL && interface_identifier != NULL, "Invalid connect arguments.");
  NEXUS_PROGRAM_PRECONDITION(provider->owner == loader && consumer->owner == loader, "plugins must belong to loader");
  NEXUS_PROGRAM_PRECONDITION(provider->plugin_initialized && !provider->plugin_failed, "provider must be loaded and not failed");
  NEXUS_PROGRAM_PRECONDITION(consumer->startable, "consumer must be admitted, and neither started nor unloaded");

  use = p_plugin_use_find(consumer, PROTEUS_INTERFACE_REQUIRES, interface_identifier, NULL);
  NEXUS_PROGRAM_PRECONDITION(use != NULL, "consumer must require the interface");

  if (p_plugin_provided_find(loader, interface_identifier) != NULL) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE,
                                        "plugin '%s' cannot be connected: the host offers interface '%s' itself",
                                        consumer->metadata.plugin_identifier, interface_identifier);
  } else {
    error = p_plugin_loader_connection_check(loader, provider, use);
  }

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    p_plugin_error_log(loader, error);

    return error;
  }

  connection.provider = provider;
  connection.consumer = consumer;
  nexus_memory_bytes_copy(use->declaration.identifier, connection.identifier, NEXUS_SIZEOF(connection.identifier));
  earlier = p_plugin_connection_find(loader, consumer, interface_identifier);

  if (earlier != NULL) {
    *earlier = connection;
  } else {
    (void)nexus_data_list_append(loader->connections, &connection);
  }

  echo_info(loader->runtime->log_context, "connected plugin '%s' to plugin '%s' over interface '%s'", consumer->metadata.plugin_identifier,
            provider->metadata.plugin_identifier, interface_identifier);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_plugin_loader_plugin_replace(PPluginLoader *loader, PPlugin *plugin, const NexusPath *path) {
  NexusError *error;
  PPlugin    *successor;
  PPlugin    *retired;
  PPlugin     exchange;
  uint_large  i;

  NexusError         *resume_error;
  ProteusState        state;
  const ProteusState *carried    = NULL; /* What the successor loads from. */
  byte               *state_copy = NULL;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL && plugin != NULL && path != NULL, "Invalid replacement arguments.");
  NEXUS_PROGRAM_PRECONDITION(plugin->owner == loader, "plugin must belong to loader");
  NEXUS_PROGRAM_PRECONDITION(plugin->plugin_initialized && !plugin->plugin_failed, "plugin must be loaded and not failed");

  /* --- ADMIT THE SUCCESSOR --- */

  error = p_plugin_loader_plugin_open(loader, path, plugin, &successor);

  if (successor == NULL) {
    return error;
  }

  error = p_plugin_loader_bindings_check(loader, plugin, successor);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    p_plugin_error_log(loader, error);
    p_plugin_loader_rollback(loader, successor);

    return error;
  }

  /* --- SUSPEND THE OLD PLUGIN --- */

  if (plugin->lifecycle.suspend != NULL) {
    nexus_memory_object_clear(state);
    error = plugin->lifecycle.suspend(plugin->user_data, &state);

    if (error == NULL || error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      error = p_plugin_callback_error_create(loader, plugin, error, GLOBAL_PROTEUS_LIBRARY_REPLACEMENT_REFUSED, "suspension");

      p_plugin_error_log(loader, error);
      p_plugin_loader_rollback(loader, successor);

      return error;
    }

    carried = &state;
  }

  /* --- INITIALIZE THE SUCCESSOR --- */

  if (carried != NULL && state.data == NULL && state.size != 0U) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_REPLACEMENT_REFUSED, "plugin '%s' suspended with a state size but no data",
                                        plugin->metadata.plugin_identifier);
  } else if (carried != NULL && state.size != 0U && successor->lifecycle.load == NULL) {
    error =
        NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_REPLACEMENT_REFUSED,
                                    "plugin '%s' suspended with state, and its successor has no load to take it", plugin->metadata.plugin_identifier);
  } else {
    /* The copy is the host's, so it survives whatever happens to the old image. */
    if (carried != NULL && state.size != 0U) {
      state_copy = (byte *)nexus_memory_allocate(state.size);
      nexus_memory_bytes_copy(state.data, state_copy, state.size);
      state.data = state_copy;
    }

    error = NEXUS_PROGRAM_ERROR_SUCCESS();

    if (successor->lifecycle.load != NULL) {
      error = successor->lifecycle.load(carried, &successor->user_data);
    }

    if (error == NULL || error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      error = p_plugin_callback_error_create(loader, successor, error, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "initialization");
    }

    if (state_copy != NULL) {
      nexus_memory_deallocate(state_copy);
    }
  }

  /* --- RESUME THE OLD PLUGIN IF THAT FAILED --- */

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    p_plugin_error_log(loader, error);
    p_plugin_loader_rollback(loader, successor);

    if (carried == NULL) {
      return error;
    }

    resume_error = plugin->lifecycle.resume(plugin->user_data);

    if (resume_error != NULL && resume_error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
      return error;
    }

    plugin->plugin_failed = TRUE;
    p_plugin_loader_bindings_clear(loader, plugin);

    resume_error = p_plugin_callback_error_create(loader, plugin, resume_error, GLOBAL_PROTEUS_LIBRARY_PLUGIN_FAILED, "resume");
    p_plugin_error_log(loader, resume_error);

    return resume_error;
  }

  successor->plugin_initialized = TRUE;

  /* --- EXCHANGE --- */

  /* The host's handle now holds the successor, and the other record the old image. */
  exchange   = *plugin;
  *plugin    = *successor;
  *successor = exchange;
  retired    = successor;

  for (i = 0; i < nexus_data_list_length_get(loader->bindings); i++) {
    const PPluginBinding *binding = (const PPluginBinding *)nexus_data_list_at_const(loader->bindings, i);

    if (binding->plugin == plugin) {
      p_plugin_loader_table_fill(plugin, &binding->declaration, &p_plugin_required_find(loader, binding->declaration.identifier)->constraint,
                                 binding->table);
    }
  }

  /* The successor's own imports were filled as it loaded; it may require less. */
  p_plugin_loader_imports_disconnect(loader, plugin, TRUE);

  for (i = 0; i < nexus_data_list_length_get(loader->connections); i++) {
    const PPluginConnection  *connection = (const PPluginConnection *)nexus_data_list_at_const(loader->connections, i);
    const PPluginContractUse *use;
    uint_large                index;

    /* A consumer that has not started is filled when it does. */
    if (connection->provider != plugin || connection->consumer->tables == NULL) {
      continue;
    }

    use = p_plugin_use_find(connection->consumer, PROTEUS_INTERFACE_REQUIRES, connection->identifier, &index);
    p_plugin_loader_table_fill(plugin, &use->declaration, &use->constraint, connection->consumer->tables[index]);
  }

  /* --- RETIRE THE OLD PLUGIN --- */

  error = NEXUS_PROGRAM_ERROR_SUCCESS();

  if (retired->lifecycle.unload != NULL) {
    error = retired->lifecycle.unload(retired->user_data);
  }

  if (error == NULL || error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    /* The successor is in service, so the replacement stands. The old plugin may
       still be using its image, which therefore stays until the loader goes. */
    error = p_plugin_callback_error_create(loader, retired, error, GLOBAL_PROTEUS_LIBRARY_UNLOAD_FAILURE, "deinitialization");
    p_plugin_error_log(loader, error);

    retired->next_pending_cleanup = loader->pending_cleanup;
    loader->pending_cleanup       = retired;
  } else {
    p_plugin_loader_rollback(loader, retired);
  }

  echo_info(loader->runtime->log_context, "successfully replaced plugin '%s' (path='%s')", plugin->metadata.plugin_identifier, path->buffer);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/*
Summary: leave the plugin's lifecycle and unload its image, failed or not.
*/
static NexusError *p_plugin_loader_plugin_deinitialize(PPluginLoader *loader, PPlugin *plugin) {
  NexusError *error;
  boolean     was_active;

  was_active        = plugin->plugin_initialized || plugin->library_loaded;
  plugin->startable = FALSE;

  /* --- DEINITIALIZE PLUGIN --- */

  if (plugin->plugin_initialized) {
    error = NEXUS_PROGRAM_ERROR_SUCCESS();

    if (plugin->lifecycle.unload != NULL) {
      error = plugin->lifecycle.unload(plugin->user_data);
    }

    if (error == NULL || error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      echo_error(loader->runtime->log_context, "plugin '%s' failed deinitialization", plugin->metadata.plugin_identifier);

      return p_plugin_callback_error_create(loader, plugin, error, GLOBAL_PROTEUS_LIBRARY_UNLOAD_FAILURE, "deinitialization");
    }

    plugin->plugin_initialized = FALSE;
    plugin->user_data          = NULL;

    p_plugin_loader_bindings_clear(loader, plugin);

    echo_debug(loader->runtime->log_context, "deinitialized plugin '%s'", plugin->metadata.plugin_identifier);
  }

  /* Its image goes next, or it never had one. */
  p_plugin_loader_imports_disconnect(loader, plugin, FALSE);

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

NexusError *proteus_plugin_loader_plugin_unload(PPluginLoader *loader, PPlugin *plugin) {
  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin != NULL, "plugin must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin->owner == loader, "plugin must belong to loader");
  NEXUS_PROGRAM_PRECONDITION(!plugin->plugin_failed, "a failed plugin can only be destroyed");

  return p_plugin_loader_plugin_deinitialize(loader, plugin);
}

NexusError *proteus_plugin_loader_plugin_destroy(PPluginLoader *loader, PPlugin *plugin) {
  NexusError *error;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin != NULL, "plugin must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin->owner == loader, "plugin must belong to loader");

  error = p_plugin_loader_plugin_deinitialize(loader, plugin);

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

  p_plugin_free(plugin);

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

uint32 proteus_plugin_loader_plugin_interface_count_get(PPluginLoader *loader, PPlugin *plugin) {
  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin != NULL, "plugin must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin->owner == loader, "plugin must belong to loader");

  return (uint32)nexus_data_list_length_get(plugin->uses);
}

ProteusPluginInterface proteus_plugin_loader_plugin_interface_get(PPluginLoader *loader, PPlugin *plugin, uint32 index) {
  const PPluginContractUse *use;
  ProteusPluginInterface    declared;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin != NULL, "plugin must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin->owner == loader, "plugin must belong to loader");
  NEXUS_PROGRAM_PRECONDITION(index < nexus_data_list_length_get(plugin->uses), "index must be below the interface count");

  use = (const PPluginContractUse *)nexus_data_list_at_const(plugin->uses, index);

  nexus_memory_object_clear(declared);
  declared.direction   = use->direction;
  declared.declaration = use->declaration;

  /* The copy has no schema behind it, and must not claim one. */
  declared.declaration.record_size = (uint32)NEXUS_SIZEOF(declared.declaration);

  if (use->direction == PROTEUS_INTERFACE_REQUIRES) {
    declared.presence   = use->presence;
    declared.constraint = use->constraint;
  }

  return declared;
}
