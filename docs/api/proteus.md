# proteus.h

Generated from the public headers; do not edit.

Proteus owns dynamic executable module admission, linkage, lifecycle
and replacement.

**Layer:**

above Nexus and Echo. Hosts include this header; plugins include
proteus_plugin_api.h instead.

**Errors:**

"asserts" in this file means a Nexus precondition: it halts a Debug build and
is compiled out of a Release build, where the misuse is undefined behaviour.

**See:**

DESIGN.md, docs/host-guide.md, docs/threat-model.md,
docs/adr/0001-immutable-admission-image,
docs/adr/0002-authenticate-by-default-confine-on-request,
docs/adr/0003-interfaces-are-macro-lists-checked-before-execution,
docs/adr/0004-replacement-suspends-the-old-plugin,
docs/adr/0005-admission-defers-an-undeclared-interface

## RUNTIME

### `PROTEUS_ECHO_LABEL`

```c
#define PROTEUS_ECHO_LABEL "Proteus"
```

### `ProteusRuntime`

```c
typedef struct ProteusRuntime ProteusRuntime;
```

ProteusRuntime owns Proteus's Echo system and logging context.

**Ownership:** borrows the caller's Echo runtime; destroy before Echo.

**Thread-safety:** synchronize runtime lifecycle and Echo configuration.

### `proteus_runtime_create`

```c
extern NEXUS_NODISCARD ProteusRuntime *proteus_runtime_create(EchoRuntime *echo, EchoSystem *parent_system);
```

proteus_runtime_create creates Proteus's runtime and Echo bindings.

**Params:**

- `echo` borrowed; must outlive the returned runtime
- `parent_system` optional borrowed parent registered in echo

**Returns:** the owned runtime.

**Ownership:** release with proteus_runtime_destroy; echo stays caller-owned.

**Errors:**

NULL echo asserts. Echo registration or context creation failures
panic with their original diagnostics; Nexus allocation panics on exhaustion.

**Thread-safety:** exclusive lifecycle access to the borrowed Echo configuration.

### `proteus_runtime_destroy`

```c
extern void proteus_runtime_destroy(ProteusRuntime *runtime);
```

proteus_runtime_destroy releases Proteus's runtime and Echo bindings.

**Params:**

- `runtime` consumed; all users of its Echo bindings must be released

**Ownership:** consumes runtime and its Echo bindings; echo stays caller-owned.

**Errors:**

NULL runtime asserts. Echo unregistration failures panic with their
original diagnostics.

**Thread-safety:** exclusive lifecycle access; no users of its bindings may remain.

### `proteus_runtime_echo_system_get`

```c
extern EchoSystem *proteus_runtime_echo_system_get(ProteusRuntime *runtime);
```

proteus_runtime_echo_system_get retrieves Proteus's Echo system.

**Returns:** the borrowed system, valid until runtime destruction begins.

**Ownership:** caller must not unregister the returned system.

**Errors:** NULL runtime asserts.

**Thread-safety:** synchronize against runtime destruction.

### `proteus_runtime_echo_context_get`

```c
extern EchoContext *proteus_runtime_echo_context_get(ProteusRuntime *runtime);
```

proteus_runtime_echo_context_get retrieves Proteus's Echo context.

**Returns:** the borrowed context, valid until runtime destruction begins.

**Ownership:** caller must not destroy the returned context.

**Errors:** NULL runtime asserts.

**Thread-safety:** synchronize against runtime destruction.

## ENGINE

### `PROTEUS_ERROR_LIBRARY_SYSTEM_IDENTIFIER`

```c
#define PROTEUS_ERROR_LIBRARY_SYSTEM_IDENTIFIER NEXUS_PROGRAM_ERROR_FACILITY_IDENTIFIER_CREATE('L', 'I', 'B', 'R')
```

### `PROTEUS_LIBRARY_ERROR_LIST`

```c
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
  X(PROTEUS_LIBRARY_MISSING_SCHEMA, 0U, 20U, library, facility)                                                                                      \
  X(PROTEUS_LIBRARY_DIGEST_MISMATCH, 0U, 21U, library, facility)
```

ProteusError, the codes Proteus returns, as GLOBAL_PROTEUS_LIBRARY\_\*.

A failure passed up from a lower layer is headed by one or more
GLOBAL_NEXUS_ERROR_FORWARD markers. Follow contained_error while the code is
that marker to reach the code that says what happened. Some failures are not
Proteus's own: capturing a file can fail with a Nexus code.

### `ProteusError`

```c
NEXUS_ERROR_FACILITY_DEFINE(ProteusError, PROTEUS_ERROR_LIBRARY_IDENTIFIER, PROTEUS_ERROR_LIBRARY_SYSTEM_IDENTIFIER, PROTEUS_LIBRARY_ERROR_LIST)
```

### `PDynamicLibrary`

```c
typedef struct PDynamicLibrary PDynamicLibrary;
```

PDynamicLibrary, one captured image and its native loader state.

The low-level layer under the plugin loader. It performs no authentication
and knows nothing of plugins, interfaces or dependencies.

**Ownership:**

from proteus_dynamic_library_create; release with
proteus_dynamic_library_destroy.

**Thread-safety:** serialize operations on one image.

### `PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM`

Summary: the image size limit of a loader that sets none, in bytes.

```c
#define PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM ((uint_large)256U * 1024U * 1024U)
```

### `proteus_dynamic_library_create`

```c
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_create(ProteusRuntime *runtime, const NexusPath *path, uint_large maximum_size,
                                                                  boolean allow_noexec_source, PDynamicLibrary **out_library);
```

proteus_dynamic_library_create captures and inspects one immutable
executable image.

On Linux, creates a sealed Nexus executable snapshot before ELF inspection.
Every later inspection and native load uses that same snapshot; path is
diagnostic information after capture. Requires executable memfds and a
usable /proc/self/fd alias at load time. No mutable/pathname fallback.
Does not authenticate bytes or validate plugin API/ABI compatibility.
Concurrent source writes can yield a mixed frozen image; trust policy must
validate those bytes. Native dependencies and host loader remain trusted.
Source-directory $ORIGIN-only sibling dependencies are unsupported.

**Params:**

- `runtime` borrowed; must outlive the resulting library
- `path` borrowed during capture; copied for diagnostics
- `maximum_size` largest accepted file length in bytes
- `allow_noexec_source` TRUE accepts a file on a noexec mount
- `out_library` out; owned image on success, NULL on failure

**Ownership:**

Caller releases the image with proteus_dynamic_library_destroy. Capture
costs a linear copy, memory-backed storage and one retained descriptor.

**Errors:**

NULL runtime, path or out_library, or a zero maximum_size, assert. Returns
capture (including an oversized or refused noexec file), mapping or structural-validation
errors without executing candidate code.

**Thread-safety:** Serialize operations on an image; distinct images may be used separately.

**See:** docs/adr/0001-immutable-admission-image

### `proteus_dynamic_library_destroy`

```c
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_destroy(PDynamicLibrary *library);
```

proteus_dynamic_library_destroy retires the native image and consumes
its snapshot.

**Params:**

- `library` owned; invalid after success, retained on failure

**Ownership:**

Success consumes library. Failure retains it and its borrowed runtime for
cleanup retries only. Never free either while cleanup remains pending.

**Errors:**

NULL library asserts. The root cause is RESIDENT while the image stays
loaded, which a pinned image does until process exit; otherwise returns native-retirement,
unmap or close errors.

**Thread-safety:** caller must quiesce image users and serialize cleanup.

### `proteus_dynamic_library_load`

```c
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_load(PDynamicLibrary *library);
```

proteus_dynamic_library_load loads the captured image through its
reserved native alias.

Native constructors run during this call. Performs no authentication;
use the plugin loader for configured admission checks before execution.

**Params:**

- `library` borrowed; caller retains ownership

**Ownership:** library is borrowed; it stays the caller's.

**Errors:**

NULL library asserts. Returns native-load errors, rejects a library whose
cleanup has begun, and refuses a snapshot alias that a resident image
already uses. Does not retry through the source pathname.

**Thread-safety:** serialize operations; the host controls native loader state.

### `proteus_dynamic_library_unload`

```c
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_unload(PDynamicLibrary *library);
```

proteus_dynamic_library_unload closes the native image and confirms it
has left the process.

Successful dlclose alone does not establish retirement. A no-load probe
retains at most one reference while residency remains. Repeated retries
consume that reference before probing again. Inspection of the frozen
bytes remains available after successful unload; a new load is permitted.

**Params:**

- `library` borrowed; caller retains ownership on every outcome

**Ownership:**

Failure preserves snapshot ownership. Keep library and runtime alive and
retry unload/destruction; load and symbol access reject pending cleanup.

**Errors:**

NULL library asserts. The root cause is RESIDENT while the image stays
loaded, which a pinned image does until process exit; returns unload failure on native
errors or an unconfirmed retirement.

**Thread-safety:** caller must quiesce image users and serialize cleanup.

### `proteus_dynamic_library_symbol_get`

```c
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_symbol_get(PDynamicLibrary *library, const char *symbol, void **out_data);
```

proteus_dynamic_library_symbol_get resolves a symbol in the loaded
image.

**Params:**

- `library` borrowed
- `symbol` borrowed for the call
- `out_data` out; NULL on failure

**Ownership:** \*out_data is borrowed until the library is unloaded.

**Errors:**

NULL library, symbol or out_data assert. Returns SYMBOL_FAILURE when
cleanup is pending or the symbol cannot be resolved.

**Thread-safety:** serialize operations on an image.

### `proteus_dynamic_library_symbol_inspect`

```c
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_symbol_inspect(PDynamicLibrary *library, const char *symbol, const void **out_data,
                                                                          uint_large *out_size);
```

proteus_dynamic_library_symbol_inspect locates a symbol in the image
bytes without executing them.

**Params:**

- `library` borrowed
- `symbol` borrowed for the call
- `out_data` out; NULL on failure
- `out_size` out; zero on failure

**Ownership:** \*out_data is borrowed until the library is destroyed.

**Errors:**

NULL library, symbol, out_data or out_size assert. Returns SYMBOL_FAILURE
once destruction has begun or when the symbol cannot be located.

**Thread-safety:** serialize operations on an image.

### `proteus_dynamic_library_data_attach`

```c
extern void proteus_dynamic_library_data_attach(PDynamicLibrary *library, void *user_data);
```

proteus_dynamic_library_data_attach stores a caller pointer on an image.

**Params:**

- `user_data` stored, never read or freed by Proteus; NULL clears it

**Ownership:** library is borrowed; user_data stays the caller's.

**Errors:** NULL library asserts.

**Thread-safety:** serialize operations on an image.

### `proteus_dynamic_library_data_get`

```c
extern void *proteus_dynamic_library_data_get(const PDynamicLibrary *library);
```

proteus_dynamic_library_data_get returns the attached pointer.

**Returns:** what was last attached, or NULL.

**Ownership:** library is borrowed; the pointer stays the caller's.

**Errors:** NULL library asserts.

**Thread-safety:** serialize operations on an image.

## PLUGIN LOADER

### `PPluginLoader`

```c
typedef struct PPluginLoader PPluginLoader;
```

PPluginLoader holds a host's policy, trust, interfaces and plugins.

Nothing is stored on disk. Trust, constraints and interfaces registered on a
loader apply to loads and replacements made after the call.

**Ownership:**

from proteus_plugin_loader_create; release with
proteus_plugin_loader_destroy.

**Thread-safety:** serialize every operation on one loader.

### `PPluginLoaderConfiguration`

```c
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
```

PPluginLoaderConfiguration, the admission policy of a loader. Zeroed
is the secure default.

By default a load needs a signature from a trusted signer, or a trusted hash
registered for the plugin identifier and version. Either one admits.
A signature that is present but does not verify is always refused.

**Fields:**

- `strict_mode` in addition to the ABI version check, also validates sizes
- `pedantic_mode` every possible check; implies strict_mode and require_signature,
  and requires a dependency list
- `security_policy.allow_unauthenticated` admits plugins with neither form; the
  require\_ flags still demand their form. Combining it with pedantic_mode is
  a programmer error.
- `security_policy.require_signature` demands a trusted signer's signature
- `security_policy.require_trusted_hash` demands a trusted hash
- `security_policy.allow_noexec_source` FALSE refuses files on noexec mounts
- `security_policy.allow_downgrade` lets a replacement have a lower version
  than the running plugin
- `maximum_image_size` bytes; 0 selects PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM

### `PPlugin`

```c
typedef struct PPlugin PPlugin;
```

PPlugin, the handle of one admitted or loaded plugin.

**Ownership:**

From proteus_plugin_loader_plugin_load or \_admit; release with
proteus_plugin_loader_plugin_destroy. It stays the same handle across a start
and a replacement. After an unload or a failed start it is good only for
unload, destroy and the functions that read what the image declares.

**Thread-safety:** serialize operations on its loader.

### `ProteusPluginInterface`

```c
typedef struct ProteusPluginInterface {
  ProteusInterfaceDirection direction;
  ProteusInterfacePresence  presence;

  ProteusVersionConstraint    constraint;
  ProteusInterfaceDeclaration declaration;
} ProteusPluginInterface;
```

ProteusPluginInterface, one interface an image requires or provides.

**Fields:**

- `direction` PROTEUS_INTERFACE_REQUIRES or PROTEUS_INTERFACE_PROVIDES
- `presence` PROTEUS_REQUIRED or PROTEUS_OPTIONAL; zero for a provided one
- `constraint` the versions a required interface accepts; zero for a provided one
- `declaration` the identifier, version and function count, without the schema

### `proteus_plugin_loader_create`

```c
extern PPluginLoader *proteus_plugin_loader_create(ProteusRuntime *runtime, PPluginLoaderConfiguration configuration);
```

proteus_plugin_loader_create makes a loader with an admission policy.

**Params:**

- `runtime` borrowed; must outlive the loader
- `configuration` copied; zeroed is the secure default

**Returns:** the owned loader.

**Ownership:** release with proteus_plugin_loader_destroy.

**Errors:**

NULL runtime, or pedantic_mode together with allow_unauthenticated, asserts.
Allocation failure panics.

**Thread-safety:**

distinct loaders are independent; they share the runtime's Echo
context.

### `proteus_plugin_loader_destroy`

```c
extern void proteus_plugin_loader_destroy(PPluginLoader *loader);
```

release a loader and retry any pending plugin cleanup.

**Params:**

- `loader` consumed

**Ownership:**

An image that is still resident is kept, with its snapshot, until process
exit.

**Errors:**

NULL loader or an undestroyed plugin asserts. Pending cleanup that fails for
any reason other than residency panics.

**Thread-safety:** exclusive access to the loader.

### `proteus_plugin_loader_trusted_hash_add`

```c
extern void proteus_plugin_loader_trusted_hash_add(PPluginLoader *loader, const byte trusted_sha256_hash[NEXUS_HASH_SHA256_SIZE],
                                                   const char *plugin_identifier, NexusSemanticVersion plugin_version);
```

proteus_plugin_loader_trusted_hash_add trusts one exact plugin file.

The digest is the SHA-256 of the whole file, as proteus_sign prints it. It
authorises that file when the plugin records this identifier and version.
One identifier and version may hold several digests.

**Params:**

- `loader` borrowed
- `trusted_sha256_hash` copied
- `plugin_identifier` exact, copied; no namespaces
- `plugin_version` from PROTEUS_VERSION

**Ownership:** loader is borrowed; the digest and identifier are copied.

**Errors:**

NULL arguments, or an identifier that is empty or longer than
PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX, assert.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_trusted_hash_add_from_string`

```c
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_trusted_hash_add_from_string(PPluginLoader *loader, const char *trusted_sha256_hash,
                                                                                      const char          *plugin_identifier,
                                                                                      NexusSemanticVersion plugin_version);
```

proteus_plugin_loader_trusted_hash_add_from_string is trusted_hash_add
for a digest in hexadecimal.

**Params:**

- `loader` borrowed
- `trusted_sha256_hash` 64 hexadecimal characters, read during the call
- `plugin_identifier` exact, copied
- `plugin_version` from PROTEUS_VERSION

**Ownership:**

loader is borrowed; the digest and identifier are copied. An
error is Nexus's.

**Errors:**

NULL arguments or an invalid identifier assert. Returns INVALID_TRUSTED_HASH
when the text is not a digest.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_trusted_hash_remove`

```c
extern boolean proteus_plugin_loader_trusted_hash_remove(PPluginLoader *loader, const byte trusted_sha256_hash[NEXUS_HASH_SHA256_SIZE],
                                                         const char *plugin_identifier, NexusSemanticVersion plugin_version);
```

proteus_plugin_loader_trusted_hash_remove revokes one digest.

running plugins stay loaded.

**Returns:** TRUE when the digest was registered for that identifier and version.

**Ownership:** loader, digest and identifier are borrowed for the call.

**Errors:** NULL arguments or an invalid identifier assert.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_trusted_hash_exists`

```c
extern boolean proteus_plugin_loader_trusted_hash_exists(const PPluginLoader *loader, const char *plugin_identifier,
                                                         NexusSemanticVersion plugin_version);
```

proteus_plugin_loader_trusted_hash_exists asks for any digest of a version.

**Returns:** TRUE when at least one is registered.

**Ownership:** loader and identifier are borrowed for the call.

**Errors:** NULL arguments or an invalid identifier assert.

**Thread-safety:** serialize against changes to the loader.

### `proteus_plugin_loader_trusted_hash_contains`

```c
extern boolean proteus_plugin_loader_trusted_hash_contains(const PPluginLoader *loader, const byte trusted_sha256_hash[NEXUS_HASH_SHA256_SIZE],
                                                           const char *plugin_identifier, NexusSemanticVersion plugin_version);
```

proteus_plugin_loader_trusted_hash_contains asks for one digest.

**Returns:** TRUE when it is registered for that identifier and version.

**Ownership:** loader, digest and identifier are borrowed for the call.

**Errors:** NULL arguments or an invalid identifier assert.

**Thread-safety:** serialize against changes to the loader.

### `proteus_plugin_loader_trusted_hash_count_get`

```c
extern uint_large proteus_plugin_loader_trusted_hash_count_get(const PPluginLoader *loader, const char *plugin_identifier,
                                                               NexusSemanticVersion plugin_version);
```

proteus_plugin_loader_trusted_hash_count_get counts a version's digests.

**Returns:** the number registered, zero when there are none.

**Ownership:** loader and identifier are borrowed for the call.

**Errors:** NULL arguments or an invalid identifier assert.

**Thread-safety:** serialize against changes to the loader.

### `proteus_plugin_loader_trusted_hashes_remove`

```c
extern uint_large proteus_plugin_loader_trusted_hashes_remove(PPluginLoader *loader, const char *plugin_identifier,
                                                              NexusSemanticVersion plugin_version);
```

proteus_plugin_loader_trusted_hashes_remove revokes a version's digests.

**Returns:** how many were removed.

**Ownership:** loader and identifier are borrowed for the call.

**Errors:** NULL arguments or an invalid identifier assert.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_trusted_hashes_clear`

```c
extern void proteus_plugin_loader_trusted_hashes_clear(PPluginLoader *loader);
```

proteus_plugin_loader_trusted_hashes_clear revokes every digest.

**Ownership:** loader is borrowed.

**Errors:** NULL loader asserts.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_trusted_signer_add`

```c
extern void proteus_plugin_loader_trusted_signer_add(PPluginLoader *loader, const byte public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE],
                                                     const char *plugin_identifier);
```

proteus_plugin_loader_trusted_signer_add trusts an author's key.

The Ed25519 key is trusted for one identifier or a namespace.
A namespace ends in ".\*": "com.acme.\*" covers identifiers beginning
"com.acme.", and not "com.acme". There is no pattern that covers every
identifier. A signature does not say how new a plugin is: use
proteus_plugin_loader_plugin_constraint_set to keep an old signed version
out.

**Params:**

- `loader` borrowed
- `public_key` copied
- `plugin_identifier` identifier or namespace, copied

**Ownership:** loader is borrowed; the key and identifier are copied.

**Errors:**

NULL arguments, an all-zero key, or an identifier that is empty or longer
than PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX, assert.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_trusted_signer_add_from_string`

```c
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_trusted_signer_add_from_string(PPluginLoader *loader, const char *public_key_hex,
                                                                                        const char *plugin_identifier);
```

proteus_plugin_loader_trusted_signer_add_from_string takes the key as hex.

It is trusted_signer_add for a key in hexadecimal.

**Params:**

- `loader` borrowed
- `public_key_hex` 64 hexadecimal characters, as proteus_sign prints them
- `plugin_identifier` identifier or namespace, copied

**Ownership:**

loader is borrowed; the key and identifier are copied. An
error is Nexus's.

**Errors:**

NULL arguments or an invalid identifier assert. Returns INVALID_SIGNER_KEY
when the text is not a key or the key is all zeros.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_trusted_signer_remove`

```c
extern boolean proteus_plugin_loader_trusted_signer_remove(PPluginLoader *loader, const byte public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE],
                                                           const char *plugin_identifier);
```

proteus_plugin_loader_trusted_signer_remove revokes one registration.

The identifier or namespace is matched as it was registered; it is not
expanded. Running plugins stay loaded.

**Returns:** TRUE when that registration existed.

**Ownership:** loader, key and identifier are borrowed for the call.

**Errors:** NULL arguments, an all-zero key or an invalid identifier assert.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_trusted_signer_contains`

```c
extern boolean proteus_plugin_loader_trusted_signer_contains(const PPluginLoader *loader,
                                                             const byte           public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE],
                                                             const char          *plugin_identifier);
```

proteus_plugin_loader_trusted_signer_contains asks for one registration.

The registration is matched as written.

**Returns:**

TRUE when that key is registered for that identifier or namespace.
A namespace that covers an identifier does not count for it.

**Ownership:** loader, key and identifier are borrowed for the call.

**Errors:** NULL arguments, an all-zero key or an invalid identifier assert.

**Thread-safety:** serialize against changes to the loader.

### `proteus_plugin_loader_trusted_signer_identifier_covers`

```c
extern boolean proteus_plugin_loader_trusted_signer_identifier_covers(const char *registered, const char *plugin_identifier);
```

proteus_plugin_loader_trusted_signer_identifier_covers tells whether a
signer registered for one identifier or namespace speaks for an identifier.

The rule a loader applies to its trusted signers, for a host that checks
signatures of its own under the same names. It reads no loader.

**Params:**

- `registered` an identifier, or a namespace ending in ".\*"
- `plugin_identifier` exact

**Returns:**

TRUE when the two are equal, or registered is "a.b.\*" and the
identifier is "a.b." followed by at least one character.

**Ownership:** both are borrowed for the call.

**Errors:** NULL arguments assert.

**Thread-safety:** safe to call concurrently.

### `proteus_plugin_loader_trusted_signers_clear`

```c
extern void proteus_plugin_loader_trusted_signers_clear(PPluginLoader *loader);
```

proteus_plugin_loader_trusted_signers_clear revokes every signer.

**Ownership:** loader is borrowed.

**Errors:** NULL loader asserts.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_dependency_allow`

```c
extern void proteus_plugin_loader_dependency_allow(PPluginLoader *loader, const char *library_name);
```

proteus_plugin_loader_dependency_allow lets plugins link one library.

A loader with no entry does not restrict dependencies, except in
pedantic_mode, which then refuses every load. With entries, a plugin naming any
other library as needed, filter or auxiliary filter is refused before any of
its code or its dependencies' code runs, and the error names that library.
Names are compared exactly as the plugin records them (usually a soname such
as "libc.so.6"). Only the plugin's own list is checked: neither the contents of
dependencies nor what they need, nor what the plugin opens while running.

**Params:**

- `loader` borrowed
- `library_name` borrowed for the call; copied

**Ownership:** loader is borrowed; the name is copied.

**Errors:** NULL arguments or an empty name assert.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_plugin_constraint_set`

```c
extern void proteus_plugin_loader_plugin_constraint_set(PPluginLoader *loader, const char *plugin_identifier,
                                                        const ProteusVersionConstraint *constraint);
```

proteus_plugin_loader_plugin_constraint_set limits one plugin's versions.

Applies to later loads of that identifier and replaces an earlier constraint
for it. A refused load returns REJECTED_VERSION before any plugin code runs.
Plugins already loaded keep running. An identifier without a constraint may
have any version.

**Params:**

- `loader` borrowed
- `plugin_identifier` exact identifier, copied; namespaces are not expanded
- `constraint` copied, because later loads are checked against it

**Ownership:** loader is borrowed; the identifier and constraint are copied.

**Errors:**

NULL arguments, an invalid identifier or form, more than
PROTEUS_VERSION_EXCLUSIONS_MAXIMUM exclusions, or a range whose minimum
exceeds its maximum, assert.

**Thread-safety:** serialize operations on a loader.

### `PROTEUS_PROVIDE`, `PROTEUS_REQUIRE`, `PROTEUS_BIND`

```c
#define PROTEUS_PROVIDE(loader, Name, table) ...
#define PROTEUS_REQUIRE(loader, Name, constraint, presence) ...
#define PROTEUS_BIND(loader, plugin, Name, table) ...
```

PROTEUS_PROVIDE, PROTEUS_REQUIRE and PROTEUS_BIND, the typed forms.

They are the typed forms of interface_provide, interface_require and
plugin_bind.
The host states what it offers and what it expects before loading; a load is
refused before any plugin code runs when a required interface is missing on
either side or its version is not accepted. Interfaces are matched by
identifier and functions by position: a function one side does not know is
NULL. A constraint that accepts another major version therefore asserts that
its table begins the same way; the schema comparison checks that only when
both sides carry a schema. An optional interface whose version is not
accepted counts as absent.
A table of another type does not compile: pointers to unrelated types cannot
be subtracted.

### `proteus_plugin_loader_interface_provide`

```c
extern void proteus_plugin_loader_interface_provide(PPluginLoader *loader, const ProteusInterfaceDeclaration *declaration, const void *table);
```

proteus_plugin_loader_interface_provide offers an interface to plugins.

Plugins loaded or started from now on are given it.

**Params:**

- `loader` borrowed
- `declaration` &proteus_interface_Name; copied
- `table` a Name struct; copied, because later loads are given it

**Ownership:**

loader is borrowed; the declaration, its schema and the table are
copied. The context in the table stays the host's and must outlive the
plugins given it.

**Errors:**

NULL arguments or an invalid declaration assert. Offering the same
identifier again replaces the earlier offer for later loads.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_interface_is_offered`

```c
extern boolean proteus_plugin_loader_interface_is_offered(const PPluginLoader *loader, const char *interface_identifier);
```

proteus_plugin_loader_interface_is_offered says whether the host offers
an interface: it was provided and not withdrawn since.

**Params:**

- `loader` borrowed
- `interface_identifier` borrowed for the call

**Returns:** TRUE when the host offers it. What plugins export does not count.

**Errors:** NULL arguments or an empty identifier assert.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_interface_withdraw`

```c
extern boolean proteus_plugin_loader_interface_withdraw(PPluginLoader *loader, const char *interface_identifier);
```

proteus_plugin_loader_interface_withdraw stops offering an interface.

Undoes interface_provide: plugins loaded, started or replaced from now on are
not given the interface, so one that requires it is refused unless a plugin
is connected to serve it. A plugin given it before keeps its table. Unload
those before what the table's context points at is released. A requirement
the host registered stays.

**Params:**

- `loader` borrowed
- `interface_identifier` borrowed for the call

**Returns:** TRUE when the host offered it.

**Errors:** NULL arguments or an empty identifier assert.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_interface_require`

```c
extern void proteus_plugin_loader_interface_require(PPluginLoader *loader, const ProteusInterfaceDeclaration *declaration,
                                                    const ProteusVersionConstraint *constraint, ProteusInterfacePresence presence);
```

proteus_plugin_loader_interface_require expects an interface of plugins.

Applies to the plugins loaded from now on.

**Params:**

- `loader` borrowed
- `declaration` &proteus_interface_Name; copied
- `constraint` copied; NULL means compatible with the declaration's version
- `presence` PROTEUS_REQUIRED or PROTEUS_OPTIONAL

**Ownership:**

loader is borrowed; the declaration, its schema and the constraint
are copied.

**Errors:**

NULL loader or declaration, an invalid declaration, constraint or
presence assert. Requiring the same identifier again replaces the earlier
requirement.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_plugin_bind`

```c
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_bind(PPluginLoader *loader, PPlugin *plugin,
                                                                     const ProteusInterfaceDeclaration *declaration, void *out_table);
```

proteus_plugin_loader_plugin_bind fills a host table from a plugin.

**Params:**

- `loader` borrowed
- `plugin` borrowed; loaded
- `declaration` &proteus_interface_Name of a required interface
- `out_table` out; a Name struct the host owns. Zeroed when the plugin does not
  provide an optional interface, and on failure.

**Ownership:**

Proteus remembers the address until unload or destroy zeroes the table, so it
must outlive the plugin. Keep a pointer to it; a copy is not updated.

**Errors:**

NULL arguments, a foreign, unloaded or failed plugin, an invalid
declaration, or an interface that was never required assert. Returns
MISSING_INTERFACE or INCOMPATIBLE_INTERFACE when a required interface cannot
be bound, which only happens to a plugin loaded before the requirement, and
SCHEMA_MISMATCH or MISSING_SCHEMA when this table's declaration fails the
schema rules against the plugin's.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_plugin_admit`

```c
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_admit(PPluginLoader *loader, const NexusPath *path, PPlugin **out_plugin);
```

proteus_plugin_loader_plugin_admit verifies one plugin without running it.

Does what proteus_plugin_loader_plugin_load does up to, and not including, the
native load, so no plugin code runs, constructors included. The plugin's
metadata and declared interfaces can then be read, and
proteus_plugin_loader_plugin_start runs exactly this image later.
The interfaces are compared here too, so offer and require all of yours
before admitting. A required interface that the host does not offer is let
through, even when the host requires it, and start refuses the plugin if it
is still not connected.
Trust, version constraints and allowed dependencies are decided here: changing
them afterwards, like removing trust from a running plugin, does not reach an
admitted one. Destroy it to withdraw it.
An admitted plugin accepts connect, as the consumer, start, destroy,
metadata_get, interface_count_get and interface_get. unload succeeds, runs nothing and gives up the admission,
after which start is no longer valid. bind and replace assert.

**Params:**

- `loader` borrowed
- `path` borrowed for the call
- `out_plugin` out; NULL on failure

**Ownership:**

Release \*out_plugin with proteus_plugin_loader_plugin_destroy, started or not,
before the loader. path is not reopened after the call.

**Errors:**

NULL arguments assert. Refuses with the codes of
proteus_plugin_loader_plugin_load, without those of native loading and of the
load callback, and without MISSING_INTERFACE for a required interface the host
does not offer.

**Thread-safety:** serialize operations on a loader.

**See:** docs/adr/0005-admission-defers-an-undeclared-interface

### `proteus_plugin_loader_plugin_admit_digest`

```c
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_admit_digest(PPluginLoader *loader, const NexusPath *path,
                                                                             const byte sha256[NEXUS_HASH_SHA256_SIZE], PPlugin **out_plugin);
```

proteus_plugin_loader_plugin_admit_digest admits a plugin only if the
image Proteus reads has this SHA-256.

As proteus_plugin_loader_plugin_admit, for a host that has already decided
which file it means: it hashed it, or a signed list names its digest. The
digest is compared with the bytes Proteus itself read, which are the bytes a
later start runs, so a file replaced in between is refused. The digest only
restricts: trust, constraints and dependencies are decided as ever, also for
a binary with a trusted signature and on a loader that admits without
authentication.

**Params:**

- `loader` borrowed
- `path` borrowed for the call
- `sha256` the digest of the whole file, as nexus_filesystem_file_digest
  gives it for NHA_SHA256; borrowed for the call
- `out_plugin` out; NULL on failure

**Ownership:** as proteus_plugin_loader_plugin_admit.

**Errors:**

NULL arguments assert. Returns DIGEST_MISMATCH for another image, before any
of it is interpreted, and what proteus_plugin_loader_plugin_admit returns.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_plugin_start`

```c
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_start(PPluginLoader *loader, PPlugin *plugin);
```

proteus_plugin_loader_plugin_start loads an admitted plugin.

Compares the plugin's interfaces with its connections and with what the host
offers and requires now, because they may have changed since admission. A
failed start ends the plugin's connections. Then gives the admitted image
to the native loader, fills its imports and calls its load callback. The file
is not read again.
Signer and hash trust, version constraints and allowed dependencies are not
checked again: a signer or hash revoked since admission does not stop the
start.

**Params:**

- `loader` borrowed; owner of the plugin
- `plugin` borrowed; admitted, and neither started nor unloaded

**Ownership:**

loader and plugin are borrowed. The handle stays the caller's,
success or not.

**Errors:**

NULL arguments, a foreign plugin, or one that is not waiting to start assert.
Returns MISSING_INTERFACE, INCOMPATIBLE_INTERFACE, SCHEMA_MISMATCH or
MISSING_SCHEMA before any plugin code runs, or LOAD_FAILURE or
INVALID_CONTRACT from native loading, the lifecycle and table checks and the
load callback. After any of them the plugin is not loaded, cannot be started
again and accepts unload, destroy, metadata_get, interface_count_get and
interface_get.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_plugin_connect`

```c
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_connect(PPluginLoader *loader, PPlugin *provider, PPlugin *consumer,
                                                                        const char *interface_identifier);
```

proteus_plugin_loader_plugin_connect lets an admitted plugin call a
loaded one.

Serves one interface the consumer requires with the table the provider
exports, for an interface the host does not offer. The host may require it
too, as an extension point it calls. The two images' own
declarations are compared by the rules for host interfaces: the consumer's
version constraint, then the schemas. Start fills the consumer's import, before
any of its code runs. An optional interface that the provider lacks, or whose
version the consumer does not accept, connects successfully and stays zero.
The connection then lasts as a bound table does. Replacing the provider
rewrites the import. Unloading or destroying the provider zeroes it and ends
the connection. Replacing the consumer connects the successor to the same
provider, and ends the connection if the successor does not require the
interface. A replacement that either side could not take is refused. Offering
the identifier on the host afterwards does not end a connection.
A consumer whose old image fails to unload after a replacement keeps in that
image the table it had, which nothing updates any more.
Connecting the same import again moves it to the new provider.

**Params:**

- `loader` borrowed
- `provider` borrowed; loaded
- `consumer` borrowed; admitted, and neither started nor unloaded
- `interface_identifier` borrowed for the call; one the consumer requires, as
  proteus_plugin_loader_plugin_interface_get reports it

**Ownership:**

loader and plugins stay the caller's, to destroy in either order. The
consumer's table points into the provider, so keep every call from a consumer
into the provider finished while the provider is replaced, unloaded or
destroyed.

**Errors:**

NULL arguments, a foreign plugin, a provider that is not loaded or has failed,
a consumer that is not waiting to start, or an interface the consumer does not
require assert. Returns INCOMPATIBLE_INTERFACE when the host offers the
identifier itself; otherwise, for a required interface, MISSING_INTERFACE or
INCOMPATIBLE_INTERFACE when the provider does not export an accepted version;
and SCHEMA_MISMATCH or MISSING_SCHEMA when the schema rules fail. A refusal
changes nothing and runs no plugin code.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_plugin_load`

```c
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_load(PPluginLoader *loader, const NexusPath *path, PPlugin **out_plugin);
```

proteus_plugin_loader_plugin_load admits, checks and loads one plugin.

It is proteus_plugin_loader_plugin_admit and \_start in one call, and leaves
no handle behind when either fails. With nothing able to connect between the
two, it refuses every missing required interface before the native load. In order: capture the file into an image; check its ELF structure, metadata
and Proteus ABI version; authenticate it; apply the version constraint and the
dependency list; compare its interfaces with the host's. Only then is the
image given to the native loader, which runs its constructors, and after that
its load callback.

**Params:**

- `loader` borrowed
- `path` borrowed for the call
- `out_plugin` out; NULL on failure

**Ownership:**

Release \*out_plugin with proteus_plugin_loader_plugin_destroy. path is not
reopened after the call.

**Errors:**

```text
NULL arguments assert. Refusals, by root code:
  INVALID_SIGNATURE      no signature record, or a signature that is damaged
  UNAUTHENTICATED        nothing the policy accepts authorises the file
  REJECTED_VERSION       the version constraint set on the loader
  DISALLOWED_DEPENDENCY  the dependency list
  INVALID_LIBRARY        dependency entries that cannot be read unambiguously
  INVALID_CONTRACT       unreadable interface records or mismatched tables
  MISSING_INTERFACE, INCOMPATIBLE_INTERFACE, SCHEMA_MISMATCH, MISSING_SCHEMA
  LOAD_FAILURE           metadata, ABI version, native loading or the plugin's
    load callback
A file that cannot be captured or is not a shared object for this machine
fails with the codes of proteus_dynamic_library_create.
```

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_plugin_unload`

```c
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_unload(PPluginLoader *loader, PPlugin *plugin);
```

proteus_plugin_loader_plugin_unload unloads a plugin, keeping the handle.

Runs the unload callback and unloads the image.
Zeroes the tables bound to the plugin and the imports of the plugins connected
to it, and ends its connections. Unloading twice succeeds. The handle
is then good only for destroy, metadata_get, interface_count_get and
interface_get. On an admitted plugin that was not started, runs nothing.

**Ownership:** loader and plugin are borrowed.

**Errors:**

NULL arguments, a foreign plugin, or one whose replacement returned
PLUGIN_FAILED assert. A failed start is not that case. Returns
UNLOAD_FAILURE when the callback fails, which leaves the plugin loaded and
its tables bound, or a forwarded native error; the root cause is RESIDENT
while the image stays in the process.

**Thread-safety:**

serialize operations on a loader, and keep every call into the
plugin finished for the duration.

### `proteus_plugin_loader_plugin_replace`

```c
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_replace(PPluginLoader *loader, PPlugin *plugin, const NexusPath *path);
```

proteus_plugin_loader_plugin_replace exchanges a loaded plugin's image.

The new image must be of the same plugin.
The successor is admitted and checked as a load is, while the old plugin runs.
A plugin with suspend then suspends; the successor loads from a copy of its
state, takes over the bound tables and connections, and the old plugin
unloads. The successor's imports are filled from the same providers, and the
imports of connected consumers are rewritten with its exports. A successor
that fails to load, or has no load for a state of size above zero, leaves the
old plugin to resume.

**Params:**

- `loader` borrowed; owner of the plugin
- `plugin` borrowed; loaded. The handle stays valid and answers for the successor.
- `path` borrowed for the call; the successor, which may be where the plugin
  was loaded from

**Ownership:**

loader and plugin are borrowed. Tables bound to the plugin, and
imports connected to it, are overwritten with the successor's.

**Errors:**

```text
NULL arguments, or a foreign, unloaded or failed plugin, assert. Returns
success once the successor is in service, even when the old plugin's unload
fails: that is logged, and its image stays until loader destruction.
On PLUGIN_FAILED the old plugin could not resume: its bound tables and the
imports connected to it are zeroed and only
proteus_plugin_loader_plugin_destroy is valid. Every other error leaves
the old plugin running and its tables untouched:
  a load's own refusals
  SCHEMA_MISMATCH, MISSING_SCHEMA
                       also the successor failing the schema of a bound table
                       or of a connection
  MISSING_INTERFACE, INCOMPATIBLE_INTERFACE
                       also a connection that the successor, or a consumer
                       connected to it, could not take
  REPLACEMENT_REFUSED  another plugin identifier, suspend failed, or state
                       that the successor has no load to take
  REJECTED_VERSION     also an older version without allow_downgrade
  LOAD_FAILURE         also the successor's load failing, which is how a state
                       version it does not know is refused
```

**Thread-safety:**

serialize operations on a loader, and keep every call into the
plugin finished for the duration.

### `proteus_plugin_loader_plugin_destroy`

```c
extern NEXUS_NODISCARD NexusError *proteus_plugin_loader_plugin_destroy(PPluginLoader *loader, PPlugin *plugin);
```

proteus_plugin_loader_plugin_destroy unloads a plugin and releases it.

Releases an admitted plugin that was never started without running it.

**Params:**

- `loader` borrowed; owner of the plugin
- `plugin` consumed on success, retained on failure

**Ownership:**

A resident image does not fail destruction: the loader takes over the plugin
and keeps its snapshot, at most until process exit.

**Errors:**

NULL arguments or a foreign plugin assert. Returns deinitialization, unload
or release errors, forwarded.

**Thread-safety:**

serialize operations on a loader, and keep every call into the
plugin finished for the duration.

### `proteus_plugin_loader_plugin_metadata_get`

```c
extern ProteusPluginMetadata proteus_plugin_loader_plugin_metadata_get(PPluginLoader *loader, PPlugin *plugin);
```

proteus_plugin_loader_plugin_metadata_get returns a plugin's identity.

**Returns:** a copy of the name, identifier and versions read from the image.

**Ownership:** loader and plugin are borrowed.

**Errors:** NULL arguments or a foreign plugin assert.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_plugin_interface_count_get`

```c
extern uint32 proteus_plugin_loader_plugin_interface_count_get(PPluginLoader *loader, PPlugin *plugin);
```

proteus_plugin_loader_plugin_interface_count_get counts declarations.

**Returns:** how many interfaces the image declares it requires or provides.

**Ownership:** loader and plugin are borrowed.

**Errors:** NULL arguments or a foreign plugin assert.

**Thread-safety:** serialize operations on a loader.

### `proteus_plugin_loader_plugin_interface_get`

```c
extern ProteusPluginInterface proteus_plugin_loader_plugin_interface_get(PPluginLoader *loader, PPlugin *plugin, uint32 index);
```

proteus_plugin_loader_plugin_interface_get reads one declaration.

**Params:**

- `index` below interface_count_get; the order is that of the image

**Returns:**

a copy of what the image declares, whether or not the host offers or
requires that interface.

**Ownership:** loader and plugin are borrowed.

**Errors:** NULL arguments, a foreign plugin or an index out of range assert.

**Thread-safety:** serialize operations on a loader.
