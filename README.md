# Proteus

Proteus owns the admission, linkage, lifecycle and replacement of dynamically
loaded executable modules.

The initial scaffold provides the standard Echo-backed runtime. Module admission,
ABI/linkage contracts, lifecycle transitions and replacement mechanics remain
open for subsequent design.

The public interface is `proteus.h`. See [DESIGN.md](DESIGN.md) for the library
boundary and dependency responsibilities.

## Contracts

A host and a plugin agree on what they may call through interfaces, each written
once as a list macro (`PROTEUS_INTERFACE_DEFINE`). The host offers and requires
them on a loader (`PROTEUS_PROVIDE`, `PROTEUS_REQUIRE`) and binds a loaded
plugin's table with `PROTEUS_BIND`; a plugin names its own in
`PROTEUS_PLUGIN_DEFINE`. A missing required interface or an unaccepted version
is refused before any plugin code runs. Function signatures are not compared
yet. `proteus.h` and `proteus_plugin_api.h` document each macro.

## Dependencies and build

On Debian 12, run `sudo apt install build-essential cmake git libssl-dev`.
Other Linux systems need C and C++ compilers, CMake 3.20+, Git and OpenSSL 3
development files. Nexus fetches stb, xxHash, BLAKE3 and Argon2 during
configuration.

Start in a new directory containing this checkout named `proteus`.
Clone the dependencies beside it.

```sh
git clone --branch public https://github.com/LordMartron94/MergeSource-Nexus.git nexus
git clone --branch public https://github.com/LordMartron94/MergeSource-Echo.git echo
```

Save this as `CMakeLists.txt` in the same parent directory.

```cmake
cmake_minimum_required(VERSION 3.20)
project(BuildProteus LANGUAGES C)
include(CTest)
add_subdirectory(nexus)
add_subdirectory(echo)
add_subdirectory(proteus)
```

Build from that parent directory.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 2 --target proteus
```

CMake consumers link `Proteus::Proteus`. Create a `ProteusRuntime` with a
caller-owned `EchoRuntime`, then destroy Proteus before destroying Echo.

## Goals

- Extreme Speed
- Security by Design (but configurable)
- Flexible

### Security Principles

- Structural Validation
- Trusted Identities (TODO: delegate to new library)
- Source verification
	- Authentication does not ultimately prevent malicious code from executing if the plugin-author wrote it, however, it does prevent malicious code being injected in the binary without breaking the signature or the trusted hash.
- Potential "complete" plugin runtime isolation 
	- Configurable per-plugin so clients can choose to load trusted plugins in the same runtime and isolate others

## Executable snapshots on Linux

Creating a dynamic library captures the candidate into a sealed executable
snapshot before inspecting ELF data. Metadata, trusted hashes, signatures and
native loading use that same snapshot. The source path is retained for
diagnostics; loading never reopens it. This closes both pathname substitution
and in-place mutation races between admission and execution.

This mechanism does not authenticate a plugin by itself. The plugin loader does:
a zeroed configuration refuses a plugin that has neither a signature from a
trusted signer nor a trusted hash. A signer is registered for one identifier or
a namespace such as `com.acme.*`. A trusted hash is the SHA-256 of the exact
plugin file. `security_policy.allow_unauthenticated` turns the requirement off,
for development builds. Capture
can observe a mixture of concurrent source writes; admission validates the
resulting frozen bytes. The kernel, native loader, host configuration and
native dependencies remain trusted.

`proteus_plugin_loader_dependency_allow` lists the native libraries a plugin may
link against. With a list, a plugin naming any other library is refused before
it is loaded; `pedantic_mode` requires one. Only the plugin's own list is read,
not what its dependencies contain or need, and it cannot stop a plugin from
opening a library while it runs.

Capture adds one linear file copy, memory-backed storage and one descriptor per
live image. Linux must permit executable, sealable memfds and provide the
`/proc/self/fd` loader alias. Failure returns an error without a source-path or
writable-file fallback. Sibling-only `$ORIGIN` dependency layouts based on the
original source directory are unsupported; use independently trusted native
search paths or absolute dependency locations.

A successful native close may leave an image resident, for example with
`NODELETE` or outstanding native references. Proteus probes retirement before
releasing its alias. Unload/destruction returns an error and retains ownership
while residency is unresolved; callers must retain the library/runtime and
retry cleanup. A pinned image stays resident until process exit; the plugin
loader takes over such a plugin on destruction and keeps its snapshot.

Capture reads the whole file into memory before any admission check. The
loader refuses files above `maximum_image_size` (256 MiB when zero) before
allocating that memory. It also refuses plugin files on `noexec` mounts unless
`security_policy.allow_noexec_source` is `TRUE`.

The regression suite uses a public test-only signing seed. It is not a
publisher credential and must never be used to sign deployment artifacts.
