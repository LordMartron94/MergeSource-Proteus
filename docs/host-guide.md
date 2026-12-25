# Host guide

For the application that loads plugins. The complete programs are
`examples/contract/greeter_host.c` and `examples/replacement/counter_host.c`;
`proteus.h` states the exact contract of each function.

## A minimal host

This is a whole program. It loads the plugin of
`examples/contract/greeter_plugin.c`, whose header `greeter_api.h` it includes,
and takes the plugin's path and the signer's public key as arguments.

```c
#include <nexus.h>
#include <echo.h>

#include <proteus.h>

#include "greeter_api.h"

static void host_log_write(void *context, const char *text) {
  (void)context;
  (void)!nexus_stdio_stdout_write_formatted("plugin says: %s\n", text);
}

/* TRUE on success; otherwise prints the error with its causes. */
static boolean host_check(NexusError *error) {
  char buffer[2048];

  if (error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    return TRUE;
  }

  (void)!nexus_program_errors_error_print(error, buffer, NEXUS_SIZEOF(buffer));
  buffer[NEXUS_SIZEOF(buffer) - 1U] = '\0';
  (void)!nexus_stdio_stderr_write_formatted("%s\n", buffer);

  return FALSE;
}

int main(int argc, char **argv) {
  EchoRuntimeConfiguration echo_configuration = echo_runtime_configuration_default();
  EchoRuntime             *echo;
  EchoSink                *sink;
  ProteusRuntime          *runtime;

  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;
  PPlugin                   *plugin;

  ExampleLog     log = {NULL, host_log_write};
  ExampleGreeter greeter;

  NexusPath path;
  int       result = 1;

  if (argc != 3) {
    return 1;
  }

  /* Proteus logs through Echo. Lines appear only with a registered sink and a
     started runtime. */
  if (!host_check(echo_runtime_create(&echo_configuration, &echo)) ||
      !host_check(echo_sink_simple_terminal_create(NULL, NULL, NTP_MILLI_SECOND, &sink)) ||
      !host_check(echo_runtime_sink_register(echo, sink)) || !host_check(echo_runtime_start(echo))) {
    return 1;
  }

  runtime = proteus_runtime_create(echo, NULL);
  nexus_memory_object_clear(configuration);
  loader = proteus_plugin_loader_create(runtime, configuration);

  if (host_check(proteus_plugin_loader_trusted_signer_add_from_string(loader, argv[2], "com.example.greeter"))) {
    PROTEUS_PROVIDE(loader, ExampleLog, &log);
    PROTEUS_REQUIRE(loader, ExampleGreeter, NULL, PROTEUS_REQUIRED);

    path = nexus_filesystem_path_create(argv[1]);

    if (host_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin))) {
      if (host_check(PROTEUS_BIND(loader, plugin, ExampleGreeter, &greeter))) {
        ExampleGreeter_greet(&greeter, "world");
        result = 0;
      }

      if (!host_check(proteus_plugin_loader_plugin_destroy(loader, plugin))) {
        return 1; /* The loader may not be destroyed while it owns a plugin. */
      }
    }
  }

  proteus_plugin_loader_destroy(loader);
  proteus_runtime_destroy(runtime);

  if (!host_check(echo_runtime_close(echo))) {
    return 1;
  }

  echo_runtime_destroy(echo);

  return result;
}
```

Link it with `Proteus::Proteus`.

## Order of work

1. Create an Echo runtime, register a sink and start it. Then
   `proteus_runtime_create`, then `proteus_plugin_loader_create`.
2. Register trust, version constraints and allowed dependencies on the loader.
3. State the interfaces: `PROTEUS_PROVIDE` for what you offer,
   `PROTEUS_REQUIRE` for what you expect.
4. `proteus_plugin_loader_plugin_load`, then `PROTEUS_BIND` for each interface
   you want to call.
5. Call the bound table: `ExampleGreeter_greet(&greeter, "world")`.
6. `proteus_plugin_loader_plugin_destroy` for every plugin, then
   `proteus_plugin_loader_destroy`, `proteus_runtime_destroy`,
   `echo_runtime_close` and `echo_runtime_destroy`, in that order.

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
ProteusVersionConstraint constraint =
    PROTEUS_VERSION_MINIMUM_EXCLUDING(PROTEUS_VERSION(1, 0, 0), PROTEUS_VERSION(1, 2, 0));

proteus_plugin_loader_plugin_constraint_set(loader, "com.acme.export", &constraint);
```

`PROTEUS_VERSION_COMPATIBLE_EXCLUDING` and `PROTEUS_VERSION_RANGE_EXCLUDING`
work the same way and count the exclusions for you.

A plugin's identifier appears in the plugin, and in the host's trust and
constraints. Keep it in one place, the header the two share:

```c
#define EXAMPLE_GREETER_IDENTIFIER "com.example.greeter"
```

Pass that name to `PROTEUS_PLUGIN_DEFINE`, `trusted_signer_add` and
`plugin_constraint_set`.

## Interfaces

Publish one header that defines your interfaces with
`PROTEUS_INTERFACE_DEFINE`, and have plugin authors include it. See
`examples/contract/greeter_api.h`.

### Defining an interface

Write the functions as a list macro, then define the interface from it:

```c
#pragma once

#include <proteus_plugin_api.h>

#define METRICS_FUNCTIONS(F, I)                                                \
  F(I, void, count, const char *, event)                                       \
  F(I, int32, total)

PROTEUS_INTERFACE_DEFINE(ExampleMetrics, "example.metrics", 1, 0, METRICS_FUNCTIONS, PROTEUS_NO_TYPES)
```

The list takes two parameters: `F`, applied once to each function, and `I`, the
interface's name, which goes first in every entry. Proteus supplies both, so
pass them through as they are. After `I` come the return type, the function name
and up to 8 type, name pairs. `typedef` array and function pointer types first.

`PROTEUS_INTERFACE_DEFINE` takes the table type's name, the identifier, the
major and minor version, the list and the named types (`PROTEUS_NO_TYPES` when
there are none), with no semicolon after it. A later minor version only appends
functions. `proteus_plugin_api.h` says how to list structs and other named types.

### Tables

An interface `ExampleGreeter` is a table: a `context` pointer followed by one
function pointer per entry, each taking the context first. Each entry also gets
a function, `ExampleGreeter_greet(&greeter, "world")`, which is
`greeter.greet(greeter.context, "world")` and returns what that returns. It
checks nothing.

- `PROTEUS_PROVIDE` copies your table. The `context` in it is what your
  functions receive.
- `proteus_plugin_loader_interface_withdraw` stops the offer, for later loads,
  starts and replacements. A plugin given the table before keeps it, so unload
  those plugins before you release what the context points at.
- `PROTEUS_REQUIRE` with a `NULL` constraint accepts versions compatible with
  the one in your header. `PROTEUS_OPTIONAL` lets a plugin lack it.
- `PROTEUS_BIND` fills a table you own. Proteus remembers its address, so it
  must outlive the plugin, and you pass around a pointer to it, never a copy.
  Unload and destroy zero it; replacement rewrites it.
- A function your header has and the plugin's does not is `NULL` in the bound
  table. Check before calling anything added in a later minor version.

An interface has a version too, and `PROTEUS_REQUIRE` takes any constraint:

```c
ProteusVersionConstraint range = PROTEUS_VERSION_RANGE(PROTEUS_VERSION(1, 0, 0), PROTEUS_VERSION(1, 5, 0));

PROTEUS_REQUIRE(loader, ExampleGreeter, &range, PROTEUS_REQUIRED);
```

To test for an optional interface, or a function of a later version, compare the
function in the table before calling it. An absent interface is zero throughout,
and `context` may be `NULL` in one that is present:

```c
if (metrics.count != NULL) {
  ExampleMetrics_count(&metrics, "greet");
}
```

Several binds need no cleanup of their own, because destroying the plugin zeroes
every table bound to it. Chain them, and destroy on either path:

```c
if (host_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin))) {
  if (host_check(PROTEUS_BIND(loader, plugin, ExampleGreeter, &greeter)) &&
      host_check(PROTEUS_BIND(loader, plugin, ExampleMetrics, &metrics))) {
    run(&greeter, &metrics);
  }

  (void)host_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
}
```

A later minor version may only append functions. Raise the major version for
any other change, and do not write a constraint that accepts two major versions
unless their tables begin the same way.

Function signatures are compared when both sides compiled their schema in,
which is the default. Building with `PROTEUS_SCHEMAS` as `0` leaves signatures
out and keeps the layouts of listed structs, which are still compared.
`pedantic_mode` requires signatures, and requires every type that is not a
scalar to appear in the interface's type list.

## Admit now, start later

`proteus_plugin_loader_plugin_load` is admission and start in one call. Take the
two apart when you need to know what a plugin declares before any of its code
runs, for instance to decide which plugins to start and in what order.

```c
if (host_check(proteus_plugin_loader_plugin_admit(loader, &path, &plugin))) {
  ProteusPluginMetadata metadata = proteus_plugin_loader_plugin_metadata_get(loader, plugin);
  uint32                count    = proteus_plugin_loader_plugin_interface_count_get(loader, plugin);
  uint32                i;

  for (i = 0U; i < count; i++) {
    ProteusPluginInterface use = proteus_plugin_loader_plugin_interface_get(loader, plugin, i);

    consider(metadata.plugin_identifier, use.direction, use.declaration.identifier);
  }

  if (host_check(proteus_plugin_loader_plugin_start(loader, plugin)) &&
      host_check(PROTEUS_BIND(loader, plugin, ExampleGreeter, &greeter))) {
    run(&greeter);
  }

  (void)host_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
}
```

Admission captures the file and checks everything a load checks before the
native loader sees it, with the same errors. That includes the interfaces, so
offer and require all of yours before admitting. The one exception is a required
interface you do not offer, even one you require: admission lets it
through, and `start` refuses the plugin with `MISSING_INTERFACE` if it is still
not connected. No plugin code runs, constructors included. `start` runs exactly
the captured image, whatever has happened to the file since. It compares
interfaces again, because the host's tables may have changed, but it does not
re-check signer or hash trust, version constraints or dependency names: a key
revoked after admission does not stop the start. To withdraw an admitted plugin,
destroy it.

Until it is started a plugin has no lifecycle. `connect` (below), `destroy` and the functions that
read its metadata and interfaces work, `unload` runs nothing and gives up the
admission, and `bind` and `replace` are programmer errors. A start that fails
leaves the handle yours to destroy; admit the file again to retry. Admitted
plugins, like loaded ones, are destroyed before the loader.

## Connecting two plugins

One plugin can call another over an interface your program does not offer. You
may require it too, as an extension point your program calls. Start the provider, admit the consumer, connect them, then start the
consumer:

```c
if (host_check(proteus_plugin_loader_plugin_load(loader, &provider_path, &provider)) &&
    host_check(proteus_plugin_loader_plugin_admit(loader, &consumer_path, &consumer))) {
  if (host_check(proteus_plugin_loader_plugin_connect(loader, provider, consumer, "example.inventory"))) {
    (void)host_check(proteus_plugin_loader_plugin_start(loader, consumer));
  }
}
```

Which identifiers to connect you read from the consumer with
`plugin_interface_get`: connect those it requires that another plugin provides
and that you neither offer nor require yourself. The plugins need nothing
special. Both include the header that defines the interface; the consumer lists
it as required and imports it, the provider lists it as provided and exports it.

Proteus compares the two images' declarations, with the consumer's version
constraint and the schema rules, before the consumer runs. A required interface
that is not connected refuses the start with `MISSING_INTERFACE`. An optional one
that the provider cannot serve stays zero in the consumer.

A connection behaves as a bound table does. Replacing the provider rewrites the
consumer's import, and is refused when a consumer could not take the successor.
Unloading or destroying the provider zeroes the import, so a consumer that stays
must check the function pointer before calling. Replacing the consumer connects
its successor to the same provider, and is refused when that is not possible.
The two may be destroyed in either order. The consumer calls the provider
directly, so no such call may be in progress while the provider is replaced,
unloaded or destroyed.

A consumer must read its import table at each call. A pointer it copied out of
the table is not updated.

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
identifier. It must also match the schema of every table bound to the old
plugin, which may be of a later minor version than you require. Unless
`allow_downgrade` is set, its version may not be lower. Then the old plugin
suspends (if it has `suspend`), the new one loads from a copy of its state, the
bound tables are rewritten and the old one unloads. The plugin handle stays the
same. A new plugin without `load` cannot take state, so it is refused with
`REPLACEMENT_REFUSED` when the old one suspends with any.

If anything fails, the old plugin keeps running with its tables unchanged,
with one exception: when the old plugin cannot resume, the call returns
`PLUGIN_FAILED`, its tables are zeroed and the only thing left to do is destroy
it.

## Unloading

`plugin_destroy` unloads and releases. `plugin_unload` only unloads; the handle
is then good for destroy and for reading metadata. Both run the plugin's
`unload` callback if it has one, and if that fails the plugin stays loaded.

A native library can refuse to leave the process, for example one linked with
`-z nodelete`. `plugin_destroy` still succeeds and the loader keeps the image
until the process exits.

## The low-level API

`proteus_dynamic_library_*` loads a shared object from an immutable copy and
looks up symbols. It checks no signature, hash, version or dependency.
