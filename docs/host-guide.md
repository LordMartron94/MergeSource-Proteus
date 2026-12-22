# Host guide

For the application that loads plugins. The complete programs are
`examples/contract/greeter_host.c` and `examples/replacement/counter_host.c`;
`proteus.h` states the exact contract of each function.

## Order of work

1. Create an Echo runtime, then `proteus_runtime_create`, then
   `proteus_plugin_loader_create`.
2. Register trust, version constraints and allowed dependencies on the loader.
3. State the interfaces: `PROTEUS_PROVIDE` for what you offer,
   `PROTEUS_REQUIRE` for what you expect.
4. `proteus_plugin_loader_plugin_load`, then `PROTEUS_BIND` for each interface
   you want to call.
5. Call through the table: `greeter.greet(greeter.context, "world")`.
6. `proteus_plugin_loader_plugin_destroy` for every plugin, then destroy the
   loader, the Proteus runtime and the Echo runtime, in that order.

Registrations apply to loads made after them. Proteus stores nothing on disk
and starts no thread. It takes no locks, so serialize your calls on a loader.

## Configuration

Start from a zeroed `PPluginLoaderConfiguration`. It loads a plugin only when a
trusted signer's signature or a trusted hash authorises the file.

| Field | Effect when `TRUE` |
| --- | --- |
| `security_policy.allow_unauthenticated` | admits plugins with neither. For development builds. A signature that is present and does not verify is still refused. |
| `security_policy.require_signature` | a trusted signer's signature is required; a trusted hash alone is not enough |
| `security_policy.require_trusted_hash` | a trusted hash is required |
| `security_policy.allow_noexec_source` | accepts plugin files on `noexec` mounts |
| `security_policy.allow_downgrade` | a replacement may have a lower version |
| `strict_mode` | the plugin's metadata and descriptor must have exactly the expected size |
| `pedantic_mode` | turns on `strict_mode` and `require_signature`, and requires function schemas and a dependency list. Cannot be combined with `allow_unauthenticated`. |

`maximum_image_size` caps the plugin file, in bytes. Zero means 256 MiB.

## Trust

A **trusted signer** is an author's Ed25519 public key, registered for one
plugin identifier or for a namespace:

```c
error = proteus_plugin_loader_trusted_signer_add_from_string(loader, key_hex, "com.acme.*");
```

`com.acme.*` covers identifiers that begin `com.acme.`, and not `com.acme`.

A **trusted hash** is the SHA-256 of one exact file, registered for an
identifier and version with `proteus_plugin_loader_trusted_hash_add`.
`proteus_sign` prints it after signing.

Removing trust affects later loads only. Plugins already loaded keep running.

A signature says who built a plugin, and nothing about age. An old, correctly
signed build with a known flaw still loads unless you exclude its version.

## Versions

Versions are written `PROTEUS_VERSION(major, minor, patch)`. A
`ProteusVersionConstraint` has one of four forms (compatible, exact, minimum,
range) and may exclude up to 8 versions. To keep a flawed plugin version out:

```c
ProteusVersionConstraint constraint = {PVF_MINIMUM, 1, PROTEUS_VERSION(1, 0, 0), 0, {PROTEUS_VERSION(1, 2, 0)}};

proteus_plugin_loader_plugin_constraint_set(loader, "com.acme.export", &constraint);
```

## Interfaces

Publish one header that defines your interfaces with
`PROTEUS_INTERFACE_DEFINE`, and have plugin authors include it. See
`examples/contract/greeter_api.h`.

- `PROTEUS_PROVIDE` copies your table. The `context` in it is what your
  functions receive.
- `PROTEUS_REQUIRE` with a `NULL` constraint accepts versions compatible with
  the one in your header. `PROTEUS_OPTIONAL` lets a plugin lack it.
- `PROTEUS_BIND` fills a table you own. Proteus remembers its address, so it
  must outlive the plugin, and you pass around a pointer to it, never a copy.
  Unload and destroy zero it; replacement rewrites it.
- A function your header has and the plugin's does not is `NULL` in the bound
  table. Check before calling anything added in a later minor version.

A later minor version may only append functions. Raise the major version for
any other change, and do not write a constraint that accepts two major versions
unless their tables begin the same way.

Function signatures are compared when both sides compiled their schema in,
which is the default. `pedantic_mode` requires it, and requires every type that
is not a scalar to appear in the interface's type list.

## Native dependencies

```c
proteus_plugin_loader_dependency_allow(loader, "libc.so.6");
proteus_plugin_loader_dependency_allow(loader, "libnexus.so");
```

With at least one entry, a plugin that names any other library is refused and
the error says which. Without entries there is no restriction, and
`pedantic_mode` refuses every load. Only names are checked: see the
[threat model](threat-model.md). `readelf -d plugin.so` lists what a plugin
names.

## Errors

Fallible functions return a `NexusError *`; success has the code
`GLOBAL_NEXUS_ERROR_SUCCESS`. Proteus's codes are `GLOBAL_PROTEUS_LIBRARY_*`,
and the list under `proteus_plugin_loader_plugin_load` says which refusal gives
which. A failure passed up from a lower layer starts with forwarding markers,
so look past them before comparing codes:

```c
while (error->code == GLOBAL_NEXUS_ERROR_FORWARD && error->contained_error != NULL) {
  error = error->contained_error;
}
```

`nexus_program_errors_error_print` renders the whole chain of causes.

Misuse of the API, such as binding an interface you never required, is a
programmer error. Debug builds stop with an assertion. **Release builds do not
check these**, and the behaviour is then undefined, so run your tests against a
Debug build. Nexus sets this by CMake build type.

## Replacement

```c
error = proteus_plugin_loader_plugin_replace(loader, plugin, &new_path);
```

Call it when no call into the plugin is in progress and none can start until it
returns. Proteus does not track calls.

The new file is admitted and checked like a load, and must have the same plugin
identifier. Unless `allow_downgrade` is set, its version may not be lower. Then
the old plugin suspends (if it has `suspend`), the new one loads from a copy of
its state, the bound tables are rewritten and the old one unloads. The plugin
handle stays the same.

If anything fails, the old plugin keeps running with its tables unchanged,
with one exception: when the old plugin cannot resume, the call returns
`PLUGIN_FAILED`, its tables are zeroed and the only thing left to do is destroy
it.

## Unloading

`plugin_destroy` unloads and releases. `plugin_unload` only unloads; the handle
is then good for destroy and for reading metadata. Both run the plugin's
`unload` callback, and if that fails the plugin stays loaded.

A native library can refuse to leave the process, for example one linked with
`-z nodelete`. `plugin_destroy` still succeeds and the loader keeps the image
until the process exits.

## The low-level API

`proteus_dynamic_library_*` loads a shared object from an immutable copy and
looks up symbols. It checks no signature, hash, version or dependency.
