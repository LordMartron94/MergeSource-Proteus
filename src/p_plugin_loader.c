#include <stdint.h>

#include <nexus.h>
#include <echo.h>

#include "../proteus.h"
#include "../proteus_plugin_api.h"
#include "./p_internal.h"

struct PPluginLoader {
  ProteusRuntime *runtime;

  PPluginLoaderConfiguration config;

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

PPluginLoader *proteus_plugin_loader_create(ProteusRuntime *runtime, PPluginLoaderConfiguration config) {
  PPluginLoader *loader;

  NEXUS_PROGRAM_PRECONDITION(runtime != NULL, "runtime must not be NULL");

  loader                  = (PPluginLoader *)nexus_memory_allocate(NEXUS_SIZEOF(*loader));
  loader->runtime         = runtime;
  loader->config          = config;
  loader->plugin_count    = 0;
  loader->pending_cleanup = NULL;

  echo_info(runtime->log_context, "Loader initialized with {strict=%s,pedantic=%s}", config.structural_validation.strict_mode ? "TRUE" : "FALSE",
            config.structural_validation.pedantic_mode ? "TRUE" : "FALSE");

  return loader;
}

void proteus_plugin_loader_destroy(PPluginLoader *loader) {
  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(loader->plugin_count == 0, "all plugins must be destroyed before destroying the loader");

  while (loader->pending_cleanup != NULL) {
    PPlugin    *plugin = loader->pending_cleanup;
    NexusError *error;

    error = p_plugin_library_release(plugin);
    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      NEXUS_PROGRAM_PANIC_ERROR(error);
    }

    loader->pending_cleanup = plugin->next_pending_cleanup;

    nexus_memory_deallocate(plugin);
  }

  nexus_memory_deallocate(loader);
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

  error = proteus_dynamic_library_create(loader->runtime, path, &library);
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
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

  /* --- INTEGRITY VALIDATION --- */

  {
    static const byte zero_hash[NEXUS_HASH_SHA256_SIZE] = {0};

    boolean hash_present;

    hash_present = !nexus_hash_equal_constant_time(plugin->metadata.sha256_hash_integrity, zero_hash, NEXUS_HASH_SHA256_SIZE);

    if (loader->config.security_policy.require_integrity_hash && !hash_present) {
      error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' is missing a required integrity hash",
                                          plugin->metadata.plugin_identifier);

      goto failure;
    }

    if (hash_present) {
      byte plugin_hash[NEXUS_HASH_SHA256_SIZE];

      const void *library_data;
      uint64      library_size;

      p_dynamic_library_mapped_data_get(plugin->library, &library_data, &library_size);

      error = p_plugin_loader_plugin_integrity_hash_get(library_data, library_size, metadata_data, metadata_size, plugin_hash, NULL);

      if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
        error = NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "issue getting integrity hash of plugin '%s'",
                                          plugin->metadata.plugin_identifier);

        goto failure;
      }

      if (!nexus_hash_equal_constant_time(plugin->metadata.sha256_hash_integrity, plugin_hash, NEXUS_HASH_SHA256_SIZE)) {
        error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "plugin '%s' integrity hash mismatch",
                                            plugin->metadata.plugin_identifier);

        goto failure;
      }
    }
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
  - Plugin authenticity validation.
  - Pedantic function schema validation.
  */

  /* --- LIBRARY LOADING --- */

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

  return NEXUS_PROGRAM_ERROR_SUCCESS();

failure:
  p_plugin_loader_rollback(loader, plugin);

  return error;
}

NexusError *proteus_plugin_loader_plugin_unload(PPluginLoader *loader, PPlugin *plugin) {
  NexusError *error;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin != NULL, "plugin must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin->owner == loader, "plugin must belong to loader");

  /* --- DEINITIALIZE PLUGIN --- */

  if (plugin->plugin_initialized) {
    error = plugin->descriptor.unload(plugin->user_data);

    if (error == NULL || error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return p_plugin_callback_error_create(loader, plugin, error, GLOBAL_PROTEUS_LIBRARY_UNLOAD_FAILURE, "deinitialization");
    }

    plugin->plugin_initialized = FALSE;
    plugin->user_data          = NULL;
  }

  /* --- UNLOAD LIBRARY --- */

  error = p_plugin_library_unload(plugin);
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_plugin_loader_plugin_destroy(PPluginLoader *loader, PPlugin *plugin) {
  NexusError *error;

  NEXUS_PROGRAM_PRECONDITION(loader != NULL, "loader must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin != NULL, "plugin must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(plugin->owner == loader, "plugin must belong to loader");

  error = proteus_plugin_loader_plugin_unload(loader, plugin);
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  error = p_plugin_library_release(plugin);
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  loader->plugin_count--;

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