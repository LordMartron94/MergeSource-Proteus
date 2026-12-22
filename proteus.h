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
  X(PROTEUS_LIBRARY_INVALID_SIGNER_KEY, 0U, 9U, library, facility)                                                                                   \
  X(PROTEUS_LIBRARY_RESIDENT, 0U, 10U, library, facility)                                                                                            \
  X(PROTEUS_LIBRARY_UNAUTHENTICATED, 0U, 11U, library, facility)                                                                                     \
  X(PROTEUS_LIBRARY_REJECTED_VERSION, 0U, 12U, library, facility)                                                                                    \
  X(PROTEUS_LIBRARY_DISALLOWED_DEPENDENCY, 0U, 13U, library, facility)                                                                               \
  X(PROTEUS_LIBRARY_INVALID_CONTRACT, 0U, 14U, library, facility)                                                                                    \
  X(PROTEUS_LIBRARY_MISSING_INTERFACE, 0U, 15U, library, facility)                                                                                   \
  X(PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE, 0U, 16U, library, facility)                                                                              \
  X(PROTEUS_LIBRARY_PLUGIN_FAILED, 0U, 17U, library, facility)                                                                                       \
  X(PROTEUS_LIBRARY_REPLACEMENT_REFUSED, 0U, 18U, library, facility)                                                                                 \
  X(PROTEUS_LIBRARY_SCHEMA_MISMATCH, 0U, 19U, library, facility)                                                                                     \
  X(PROTEUS_LIBRARY_MISSING_SCHEMA, 0U, 20U, library, facility)

NEXUS_ERROR_FACILITY_DEFINE(ProteusError, PROTEUS_ERROR_LIBRARY_IDENTIFIER, PROTEUS_ERROR_LIBRARY_SYSTEM_IDENTIFIER, PROTEUS_LIBRARY_ERROR_LIST)

typedef struct PDynamicLibrary PDynamicLibrary;

/* Image size limit that the plugin loader applies when none is configured. */
#define PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM ((uint_large)256U * 1024U * 1024U)

/*
Summary: capture and inspect one immutable executable image.
Description:
  On Linux, creates a sealed Nexus executable snapshot before ELF inspection.
  Every later inspection and native load uses that same snapshot; path is
  diagnostic information after capture. Requires executable memfds and a
  usable /proc/self/fd alias at load time. No mutable/pathname fallback.
  Does not authenticate bytes or validate plugin API/ABI compatibility.
  Concurrent source writes can yield a mixed frozen image; trust policy must
  validate those bytes. Native dependencies and host loader remain trusted.
  Source-directory $ORIGIN-only sibling dependencies are unsupported.
Params:
  runtime      borrowed; must outlive the resulting library
  path         borrowed during capture; copied for diagnostics
  maximum_size largest accepted file length in bytes
  allow_noexec_source  TRUE accepts a file on a noexec mount
  out_library  out; owned image on success, NULL on failure
Ownership:
  Caller releases the image with proteus_dynamic_library_destroy. Capture
  costs a linear copy, memory-backed storage and one retained descriptor.
Errors:
  NULL runtime, path or out_library, or a zero maximum_size, assert. Returns
  capture (including an oversized or refused noexec file), mapping or structural-validation
  errors without executing candidate code.
Thread-safety:
  Serialize operations on an image; distinct images may be used separately.
See: docs/adr/0001-immutable-admission-image
*/
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_create(ProteusRuntime *runtime, const NexusPath *path, uint_large maximum_size,
                                                                  boolean allow_noexec_source, PDynamicLibrary **out_library);
/*
Summary: retire the native image and consume its snapshot owner.
Params: library  owned; invalid after success, retained on failure
Ownership:
  Success consumes library. Failure retains it and its borrowed runtime for
  cleanup retries only. Never free either while cleanup remains pending.
Errors:
  NULL library asserts. The root cause is RESIDENT while the image stays
  loaded, which a pinned image does until process exit; otherwise returns native-retirement,
  unmap or close errors.
Thread-safety: caller must quiesce image users and serialize cleanup.
*/
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_destroy(PDynamicLibrary *library);

/*
Summary: load the captured image through its reserved native alias.
Description:
  Native constructors run during this call. Performs no authentication;
  use the plugin loader for configured admission checks before execution.
Params: library  borrowed; caller retains ownership
Errors:
  NULL library asserts. Returns native-load errors, rejects a library whose
  cleanup has begun, and refuses a snapshot alias that a resident image
  already uses. Does not retry through the source pathname.
Thread-safety: serialize operations; the host controls native loader state.
*/
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_load(PDynamicLibrary *library);
/*
Summary: close native execution and confirm alias retirement.
Description:
  Successful dlclose alone does not establish retirement. A no-load probe
  retains at most one reference while residency remains. Repeated retries
  consume that reference before probing again. Inspection of the frozen
  bytes remains available after successful unload; a new load is permitted.
Params: library  borrowed; caller retains ownership on every outcome
Ownership:
  Failure preserves snapshot ownership. Keep library and runtime alive and
  retry unload/destruction; load and symbol access reject pending cleanup.
Errors:
  NULL library asserts. The root cause is RESIDENT while the image stays
  loaded, which a pinned image does until process exit; returns unload failure on native
  errors or an unconfirmed retirement.
Thread-safety: caller must quiesce image users and serialize cleanup.
*/
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_unload(PDynamicLibrary *library);

/*
Summary: resolve a symbol in the loaded native image.
Params:
  library   borrowed
  symbol    borrowed for the call
  out_data  out; NULL on failure
Ownership: *out_data is borrowed until the library is unloaded.
Errors:
  NULL library, symbol or out_data assert. Returns SYMBOL_FAILURE when
  cleanup is pending or the symbol cannot be resolved.
*/
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_symbol_get(PDynamicLibrary *library, const char *symbol, void **out_data);
/*
Summary: locate a symbol in the frozen image bytes without executing them.
Params:
  library   borrowed
  symbol    borrowed for the call
  out_data  out; NULL on failure
  out_size  out; zero on failure
Ownership: *out_data is borrowed until the library is destroyed.
Errors:
  NULL library, symbol, out_data or out_size assert. Returns SYMBOL_FAILURE
  once destruction has begun or when the symbol cannot be located.
*/
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_symbol_inspect(PDynamicLibrary *library, const char *symbol, const void **out_data,
                                                                          uint_large *out_size);

extern void  proteus_dynamic_library_data_attach(PDynamicLibrary *library, void *user_data);
extern void *proteus_dynamic_library_data_get(const PDynamicLibrary *library);

/*
The below API is significantly safer to use and internally uses the low-level wrapper API.
*/

typedef struct PPluginLoader PPluginLoader;

/*
Summary: admission policy of a plugin loader. Zeroed is the secure default.
Description:
  By default a load needs a signature from a trusted signer, or a trusted hash
  registered for the plugin identifier and version. Either one admits.
  A signature that is present but does not verify is always refused.
Fields:
  strict_mode    in addition to the ABI version check, also validates sizes
  pedantic_mode  every possible check; implies strict_mode and require_signature,
    and requires a dependency list
  security_policy.allow_unauthenticated  admits plugins with neither form; the
    require_ flags still demand their form. Combining it with pedantic_mode is
    a programmer error.
  security_policy.require_signature     demands a trusted signer's signature
  security_policy.require_trusted_hash  demands a trusted hash
  security_policy.allow_noexec_source   FALSE refuses files on noexec mounts
  security_policy.allow_downgrade       lets a replacement have a lower version
    than the running plugin
  maximum_image_size  bytes; 0 selects PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM
*/
typedef struct PPluginLoaderConfiguration {
  boolean strict_mode;
  boolean pedantic_mode;

  struct {
    boolean allow_unauthenticated;
    boolean require_signature;
    boolean require_trusted_hash;
    boolean allow_noexec_source;
    boolean allow_downgrade;
  } security_policy;

  uint_large maximum_image_size;
} PPluginLoaderConfiguration;

typedef struct PPlugin PPlugin;

/*
Summary: create a loader with the given admission policy.
Params: runtime  borrowed; must outlive the loader
Returns: the owned loader; release with proteus_plugin_loader_destroy.
Errors:
  NULL runtime, or pedantic_mode together with allow_unauthenticated, asserts.
*/
extern PPluginLoader *proteus_plugin_loader_create(ProteusRuntime *runtime, PPluginLoaderConfiguration configuration);
/*
Summary: release a loader and retry any pending plugin cleanup.
Params: loader  consumed
Ownership:
  An image that is still resident is kept, with its snapshot, until process
  exit.
Errors:
  NULL loader or an undestroyed plugin asserts. Pending cleanup that fails for
  any reason other than residency panics.
Thread-safety: exclusive access to the loader.
*/
extern void proteus_plugin_loader_destroy(PPluginLoader *loader);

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

/*
A trusted hash is the SHA-256 of the exact plugin file.

A signer's plugin_identifier is either exact or a namespace ending in ".*":
"com.acme.*" covers identifiers beginning "com.acme.", and not "com.acme".
remove and contains act on the registration as written, without expanding it.
*/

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

/*
Summary: allow plugins to link against one native library.
Description:
  A loader with no entry does not restrict dependencies, except in
  pedantic_mode, which then refuses every load. With entries, a plugin naming any
  other library as needed, filter or auxiliary filter is refused before any of
  its code or its dependencies' code runs, and the error names that library.
  Names are compared exactly as the plugin records them (usually a soname such
  as "libc.so.6"). Only the plugin's own list is checked: neither the contents of
  dependencies nor what they need, nor what the plugin opens while running.
Params:
  loader        borrowed
  library_name  borrowed for the call; copied
Errors: NULL arguments or an empty name assert.
Thread-safety: serialize operations on a loader.
*/
extern void proteus_plugin_loader_dependency_allow(PPluginLoader *loader, const char *library_name);

/*
Summary: state which versions of one plugin the loader accepts.
Description:
  Applies to later loads of that identifier and replaces an earlier constraint
  for it. A refused load returns REJECTED_VERSION before any plugin code runs.
  Plugins already loaded keep running. An identifier without a constraint may
  have any version.
Params:
  loader             borrowed
  plugin_identifier  exact identifier, copied; namespaces are not expanded
  constraint         copied, because later loads are checked against it
Errors:
  NULL arguments, an invalid identifier or form, more than
  PROTEUS_VERSION_EXCLUSIONS_MAXIMUM exclusions, or a range whose minimum
  exceeds its maximum, assert.
*/
extern void proteus_plugin_loader_plugin_constraint_set(PPluginLoader *loader, const char *plugin_identifier,
                                                        const ProteusVersionConstraint *constraint);

/*
Contracts. The host states what it offers and what it expects before loading;
a load is refused before any plugin code runs when a required interface is
missing on either side or its version is not accepted. Interfaces are matched by
identifier and functions by position: a function one side does not know is NULL,
and a constraint that accepts another major version asserts that its table
begins the same way. An optional interface whose version is not accepted counts
as absent.

The macros are the documented form. A table of another type does not compile:
pointers to unrelated types cannot be subtracted.
*/
#define PROTEUS_PROVIDE(loader, Name, table)                                                                                                         \
  ((void)NEXUS_SIZEOF((table) - (const Name *)0), proteus_plugin_loader_interface_provide((loader), &proteus_interface_##Name.declaration, (table)))
#define PROTEUS_REQUIRE(loader, Name, constraint, presence)                                                                                          \
  proteus_plugin_loader_interface_require((loader), &proteus_interface_##Name.declaration, (constraint), (presence))
#define PROTEUS_BIND(loader, plugin, Name, table)                                                                                                    \
  ((void)NEXUS_SIZEOF((table) - (Name *)0), proteus_plugin_loader_plugin_bind((loader), (plugin), &proteus_interface_##Name.declaration, (table)))

/*
Summary: offer an interface to the plugins loaded from now on.
Params:
  loader       borrowed
  declaration  &proteus_interface_Name; copied
  table        a Name struct; copied, because later loads are given it
Errors: NULL arguments or an invalid declaration assert. Offering the same
  identifier again replaces the earlier offer for later loads.
Thread-safety: serialize operations on a loader.
*/
extern void proteus_plugin_loader_interface_provide(PPluginLoader *loader, const ProteusInterfaceDeclaration *declaration, const void *table);

/*
Summary: expect the plugins loaded from now on to provide an interface.
Params:
  loader       borrowed
  declaration  &proteus_interface_Name; copied
  constraint   copied; NULL means compatible with the declaration's version
  presence     PROTEUS_REQUIRED or PROTEUS_OPTIONAL
Errors: NULL loader or declaration, an invalid declaration, constraint or
  presence assert. Requiring the same identifier again replaces the earlier
  requirement.
Thread-safety: serialize operations on a loader.
*/
extern void proteus_plugin_loader_interface_require(PPluginLoader *loader, const ProteusInterfaceDeclaration *declaration,
                                                    const ProteusVersionConstraint *constraint, uint32 presence);

/*
Summary: fill a host table with a plugin's functions.
Params:
  loader       borrowed
  plugin       borrowed; loaded
  declaration  &proteus_interface_Name of a required interface
  out_table    out; a Name struct the host owns. Zeroed when the plugin does not
    provide an optional interface, and on failure.
Returns: MISSING_INTERFACE or INCOMPATIBLE_INTERFACE when a required interface
  cannot be bound, which only happens to a plugin loaded before the requirement.
Ownership:
  Proteus remembers the address until unload or destroy zeroes the table, so it
  must outlive the plugin. Keep a pointer to it; a copy is not updated.
Errors:
  NULL arguments, a foreign or unloaded plugin, or an interface that was never
  required assert.
Thread-safety: serialize operations on a loader.
*/
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_bind(PPluginLoader *loader, PPlugin *plugin,
                                                                     const ProteusInterfaceDeclaration *declaration, void *out_table);

extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_load(PPluginLoader *loader, const NexusPath *path, PPlugin **out_plugin);
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_unload(PPluginLoader *loader, PPlugin *plugin);
/*
Summary: exchange a loaded plugin for another image of the same plugin.
Description:
  The successor is admitted and checked as a load is, while the old plugin runs.
  A plugin with suspend then suspends; the successor loads from a copy of its
  state, takes over the bound tables, and the old plugin unloads. A successor
  that fails to load leaves the old plugin to resume.
Params:
  loader  borrowed; owner of the plugin
  plugin  borrowed; loaded. The handle stays valid and answers for the successor.
  path    borrowed; the successor, which may be where the plugin was loaded from
Ownership: tables bound to the plugin are overwritten with the successor's.
Returns:
  success once the successor is in service, even when the old plugin's unload
  fails: that is logged, and its image stays until loader destruction.
  On PLUGIN_FAILED the old plugin could not resume: its tables are zeroed and
  only proteus_plugin_loader_plugin_destroy is valid. Every other error leaves
  the old plugin running and its tables untouched:
    a load's own refusals
    REPLACEMENT_REFUSED  another plugin identifier, or suspend failed
    REJECTED_VERSION     also an older version without allow_downgrade
    LOAD_FAILURE         also the successor's load failing, which is how a state
                         version it does not know is refused
Errors:
  NULL arguments, or a foreign, unloaded or failed plugin, assert.
Thread-safety: serialize operations on a loader, and keep every call into the
  plugin finished for the duration.
*/
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_replace(PPluginLoader *loader, PPlugin *plugin, const NexusPath *path);
/*
Summary: deinitialize a plugin and release it.
Params:
  loader  borrowed; owner of the plugin
  plugin  consumed on success, retained on failure
Ownership:
  A resident image does not fail destruction: the loader takes over the plugin
  and keeps its snapshot, at most until process exit.
Errors:
  NULL arguments or a foreign plugin assert. Returns deinitialization, unload
  or release errors.
Thread-safety: serialize operations on a loader.
*/
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_destroy(PPluginLoader *loader, PPlugin *plugin);
extern ProteusPluginMetadata       proteus_plugin_loader_plugin_metadata_get(PPluginLoader *loader, PPlugin *plugin);

/*
TODO:
- Extract trusted hash manager into credential library
- Extract signature and trusted identity stuff into credential library
*/
