# Plugin guide

For authors of plugins. Start by copying
`examples/contract/greeter_plugin.c`; `examples/replacement/counter_plugin.c`
adds state that survives replacement.

## What a plugin contains

The host publishes a header with its interfaces. Include it, along with
`<proteus_plugin_api.h>`, and write four things:

1. `PROTEUS_IMPORT_DEFINE(Name);` for each interface you use. It defines
   `Name_import`, which holds the host's functions before `load` runs.
2. `PROTEUS_EXPORT_DEFINE(Name) = {context, function, ...};` for each interface
   you provide. It defines `Name_export`. Each function takes the context
   first.
3. A `ProteusPluginLifecycle` with your callbacks.
4. One `PROTEUS_PLUGIN_DEFINE`, naming the plugin, its identifier, its version,
   both interface lists and the lifecycle.

Every function in an imported table that the host does not have is `NULL`, and
an absent optional interface is all `NULL`. Compare the function itself before
calling; `context` may be `NULL` in an interface that is present:

```c
if (AppMetrics_import.count != NULL) {
  AppMetrics_import.count(AppMetrics_import.context, "greet");
}
```

Choose an identifier you control, such as `com.example.greeter`. Hosts register
trust by it, and a replacement must keep it. A `#define` for it in the header
you share with the host saves the two from spelling it differently.

## Lifecycle

| Callback | When | Required |
| --- | --- | --- |
| `load` | after the image is loaded and the imports are filled | yes |
| `unload` | before the image is unloaded | yes |
| `suspend` | before your replacement loads | with `resume`, or neither |
| `resume` | when your replacement failed to load | with `suspend`, or neither |

Each returns `NEXUS_PROGRAM_ERROR_SUCCESS()` or a Nexus error. To fail with a
message, `return PROTEUS_PLUGIN_FAILURE("unknown state version");`. `NULL` also
counts as a failure and says nothing. For error codes of your own, define a list
with `NEXUS_ERROR_FACILITY_DEFINE`. The host logs your error and returns a
Proteus code.

- `unload` must leave nothing running: stop your threads and remove anything
  that points into your image. It must also work on a suspended instance.
- `suspend` releases what a successor needs to claim, such as a port or a file.
  If it returns an error, you are still running.
- `resume` takes those back. If it fails, the plugin is dead.

## State across replacement

`suspend` fills a `ProteusState` with bytes and a version number of your own.
The bytes remain yours and must stay valid until you are unloaded or resumed.
The successor's `load` gets a copy that is valid only during that call.

Treat the state as input from another build. Check its version and size, and
return an error for anything you do not know; the old plugin then resumes. Do
not put pointers into your own image in it. `load` gets `NULL` on a first load
and when the predecessor has no `suspend`.

## Interfaces and types

The definition of an interface belongs to the host; `proteus_plugin_api.h`
explains how one is written. Build against the host's header as it is, without
copying declarations by hand: Proteus compares type names as written, sizes,
and the layout of listed structs, and cannot tell two different types apart if
those agree.

## Building

```cmake
add_library(my_plugin SHARED my_plugin.c)
target_link_libraries(my_plugin PRIVATE Proteus::PluginAPI)
set_target_properties(my_plugin PROPERTIES C_VISIBILITY_PRESET hidden)
```

The host accepts only a plugin built with the same Proteus ABI version. Build
it with the same CMake build type as the host, because Nexus changes its public
definitions between Debug and Release.

Link as little as you can. A host may refuse any library it has not listed.
A plugin linked with `Proteus::PluginAPI` names `libc.so.6` and, because a
callback's success value lives in Nexus, `libnexus.so`; it can also name
`libecho.so`, which the target links, unless your linker drops unused libraries.
Hosts that restrict dependencies need those listed. `readelf -d my_plugin.so`
shows the names.
Sibling libraries found through `$ORIGIN` do not resolve, because Proteus loads
a copy of your file from memory.

## Signing

The key is 32 random bytes in a file that you own and nobody else can read.

```sh
(umask 077 && head -c 32 /dev/urandom > author.seed)
proteus_sign my_plugin.so author.seed
proteus_sign --public-key author.seed
```

The first signing command writes the signature into the file and prints the
public key and the file's SHA-256. Give hosts the public key over a channel
they trust. Sign again after every build. Sign only a file that nothing else is
using or can write to.

The seed is stored unencrypted. Whoever reads it can sign plugins as you, so
keep it off build machines that others control, and out of your repository.
