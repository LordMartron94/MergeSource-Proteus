/*
Summary: Proteus owns dynamic executable module admission, linkage, lifecycle
  and replacement.
Layer: executable module management above Nexus and Echo.
See: DESIGN.md
*/
#pragma once

#include <nexus.h>
#include <echo.h>

#include "proteus_plugin_api.h"

/*
This header file is intended for applications using Proteus to load plugins.

For plugins developed for such software, use 'proteus_plugin_api.h' instead.
*/

/* ---------------------------------------------------------------------------- */
/* RUNTIME                                                                      */
/* ---------------------------------------------------------------------------- */

#ifndef PROTEUS_ECHO_LABEL
#  define PROTEUS_ECHO_LABEL "Proteus"
#endif

/*
Summary: ProteusRuntime owns Proteus's Echo system and logging context.
Ownership: borrows the caller's Echo runtime; destroy before Echo.
Thread-safety: synchronize runtime lifecycle and Echo configuration.
*/
typedef struct ProteusRuntime ProteusRuntime;

/*
Summary: proteus_runtime_create creates Proteus's runtime and Echo bindings.
Params:
  echo           borrowed; must outlive the returned runtime
  parent_system  optional borrowed parent registered in echo
Returns: the owned runtime.
Ownership: release with proteus_runtime_destroy; echo stays caller-owned.
Errors: NULL echo asserts. Echo registration or context creation failures
  panic with their original diagnostics; Nexus allocation panics on exhaustion.
Thread-safety: exclusive lifecycle access to the borrowed Echo configuration.
*/
extern NEXUS_NODISCARD ProteusRuntime *proteus_runtime_create(EchoRuntime *echo, EchoSystem *parent_system);

/*
Summary: proteus_runtime_destroy releases Proteus's runtime and Echo bindings.
Params: runtime  consumed; all users of its Echo bindings must be released
Ownership: consumes runtime and its Echo bindings; echo stays caller-owned.
Errors: NULL runtime asserts. Echo unregistration failures panic with their
  original diagnostics.
Thread-safety: exclusive lifecycle access; no users of its bindings may remain.
*/
extern void proteus_runtime_destroy(ProteusRuntime *runtime);

/*
Summary: proteus_runtime_echo_system_get retrieves Proteus's Echo system.
Returns: the borrowed system, valid until runtime destruction begins.
Ownership: caller must not unregister the returned system.
Errors: NULL runtime asserts.
Thread-safety: synchronize against runtime destruction.
*/
extern EchoSystem *proteus_runtime_echo_system_get(ProteusRuntime *runtime);

/*
Summary: proteus_runtime_echo_context_get retrieves Proteus's Echo context.
Returns: the borrowed context, valid until runtime destruction begins.
Ownership: caller must not destroy the returned context.
Errors: NULL runtime asserts.
Thread-safety: synchronize against runtime destruction.
*/
extern EchoContext *proteus_runtime_echo_context_get(ProteusRuntime *runtime);

/* ---------------------------------------------------------------------------- */
/* ENGINE                                                                       */
/* ---------------------------------------------------------------------------- */

#define PROTEUS_ERROR_LIBRARY_IDENTIFIER        NEXUS_PROGRAM_ERROR_LIBRARY_IDENTIFIER_CREATE('P', 'R', 'T', 'S')
#define PROTEUS_ERROR_LIBRARY_SYSTEM_IDENTIFIER NEXUS_PROGRAM_ERROR_FACILITY_IDENTIFIER_CREATE('L', 'I', 'B', 'R')

#define PROTEUS_LIBRARY_ERROR_LIST(X, library, facility)                                                                                             \
  X(PROTEUS_LIBRARY_UNRECOGNIZED_FORMAT, 0U, 1U, library, facility)                                                                                  \
  X(PROTEUS_LIBRARY_INVALID_PATH, 0U, 2U, library, facility)                                                                                         \
  X(PROTEUS_LIBRARY_INVALID_LIBRARY, 0U, 3U, library, facility)                                                                                      \
  X(PROTEUS_LIBRARY_LOAD_FAILURE, 0U, 4U, library, facility)                                                                                         \
  X(PROTEUS_LIBRARY_UNLOAD_FAILURE, 0U, 5U, library, facility)                                                                                       \
  X(PROTEUS_LIBRARY_SYMBOL_FAILURE, 0U, 6U, library, facility)                                                                                       \
  X(PROTEUS_LIBRARY_INVALID_TRUSTED_HASH, 0U, 7U, library, facility)                                                                                 \
  X(PROTEUS_LIBRARY_INVALID_SIGNATURE, 0U, 8U, library, facility)                                                                                    \
  X(PROTEUS_LIBRARY_INVALID_SIGNER_KEY, 0U, 9U, library, facility)

NEXUS_ERROR_FACILITY_DEFINE(NoesisLaurenError, PROTEUS_ERROR_LIBRARY_IDENTIFIER, PROTEUS_ERROR_LIBRARY_SYSTEM_IDENTIFIER, PROTEUS_LIBRARY_ERROR_LIST)

typedef struct PDynamicLibrary PDynamicLibrary;

/*
The following functions are the core low-level API.

Note that these do NOT guarantee safety or validate Proteus API/ABI compatibility.

These are essentially wrappers around dlopen and dlclose, with some structural validation.
*/

extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_create(ProteusRuntime *runtime, const NexusPath *path, PDynamicLibrary **out_library);
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_destroy(PDynamicLibrary *library);

extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_load(PDynamicLibrary *library);
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_unload(PDynamicLibrary *library);

extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_symbol_get(PDynamicLibrary *library, const char *symbol, void **out_data);
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_symbol_inspect(PDynamicLibrary *library, const char *symbol, const void **out_data,
                                                                          uint_large *out_size);

extern void  proteus_dynamic_library_data_attach(PDynamicLibrary *library, void *user_data);
extern void *proteus_dynamic_library_data_get(const PDynamicLibrary *library);

/*
The below API is significantly safer to use and internally uses the low-level wrapper API.
*/

typedef struct PPluginLoader PPluginLoader;

typedef struct PPluginLoaderConfiguration {
  struct {
    boolean strict_mode;   /* in strict_mode, in addition to the ABI version check, also validates the size. */
    boolean pedantic_mode; /* in pedantic_mode does every possible check */
  } structural_validation;

  struct {
    boolean
        require_integrity_hash; /* If required it needs an integrity hash supplied for the plugin, otherwise it only checks if the supplied hash is non-0. */

    boolean require_trusted_hash;
    boolean require_signature;
    boolean require_trusted_signer;
  } security_policy;
} PPluginLoaderConfiguration;

typedef struct PPlugin PPlugin;

extern PPluginLoader *proteus_plugin_loader_create(ProteusRuntime *runtime, PPluginLoaderConfiguration configuration);
extern void           proteus_plugin_loader_destroy(PPluginLoader *loader);

extern void proteus_plugin_loader_trusted_hash_add(PPluginLoader *loader, const byte trusted_sha256_hash[NEXUS_HASH_SHA256_SIZE],
                                                   const char *plugin_identifier, NexusSemanticVersion plugin_version);
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_trusted_hash_add_from_string(PPluginLoader *loader, const char *trusted_sha256_hash,
                                                                                      const char          *plugin_identifier,
                                                                                      NexusSemanticVersion plugin_version);
extern boolean    proteus_plugin_loader_trusted_hash_remove(PPluginLoader *loader, const byte trusted_sha256_hash[NEXUS_HASH_SHA256_SIZE],
                                                            const char *plugin_identifier, NexusSemanticVersion plugin_version);
extern boolean    proteus_plugin_loader_trusted_hash_exists(const PPluginLoader *loader, const char *plugin_identifier,
                                                            NexusSemanticVersion plugin_version);
extern boolean    proteus_plugin_loader_trusted_hash_contains(const PPluginLoader *loader, const byte trusted_sha256_hash[NEXUS_HASH_SHA256_SIZE],
                                                              const char *plugin_identifier, NexusSemanticVersion plugin_version);
extern uint_large proteus_plugin_loader_trusted_hash_count_get(const PPluginLoader *loader, const char *plugin_identifier,
                                                               NexusSemanticVersion plugin_version);
extern uint_large proteus_plugin_loader_trusted_hashes_remove(PPluginLoader *loader, const char *plugin_identifier,
                                                              NexusSemanticVersion plugin_version);
extern void       proteus_plugin_loader_trusted_hashes_clear(PPluginLoader *loader);

extern void proteus_plugin_loader_trusted_signer_add(PPluginLoader *loader, const byte public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE],
                                                     const char *plugin_identifier);
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_trusted_signer_add_from_string(PPluginLoader *loader, const char *public_key_hex,
                                                                                        const char *plugin_identifier);
extern boolean proteus_plugin_loader_trusted_signer_remove(PPluginLoader *loader, const byte public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE],
                                                           const char *plugin_identifier);
extern boolean proteus_plugin_loader_trusted_signer_contains(const PPluginLoader *loader,
                                                             const byte           public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE],
                                                             const char          *plugin_identifier);
extern void    proteus_plugin_loader_trusted_signers_clear(PPluginLoader *loader);

extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_load(PPluginLoader *loader, const NexusPath *path, PPlugin **out_plugin);
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_unload(PPluginLoader *loader, PPlugin *plugin);
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_destroy(PPluginLoader *loader, PPlugin *plugin);
extern ProteusPluginMetadata       proteus_plugin_loader_plugin_metadata_get(PPluginLoader *loader, PPlugin *plugin);

/*
TODO:
- Extract trusted hash manager into credential library
- Extract signature and trusted identity stuff into credential library
*/
