# Proteus

Proteus owns the admission, linkage, lifecycle and replacement of dynamically
loaded executable modules.

The initial scaffold provides the standard Echo-backed runtime. Module admission,
ABI/linkage contracts, lifecycle transitions and replacement mechanics remain
open for subsequent design.

The public interface is `proteus.h`. See [DESIGN.md](DESIGN.md) for the library
boundary and dependency responsibilities.

Within MergeSource, build the shared library with:

```sh
make TARGET=proteus JOBS=2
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
	- The hash mechanism does not ultimately prevent malicious code from executing if the plugin-author wrote it, however, it does prevent malicious code being injected in the binary without altering the hash.
- Potential "complete" plugin runtime isolation 
	- Configurable per-plugin so clients can choose to load trusted plugins in the same runtime and isolate others
## Executable snapshots on Linux

Creating a dynamic library captures the candidate into a sealed executable
snapshot before inspecting ELF data. Metadata, integrity hashes, signatures and
native loading use that same snapshot. The source path is retained for
diagnostics; loading never reopens it. This closes both pathname substitution
and in-place mutation races between admission and execution.

This mechanism does not authenticate a plugin by itself. Configure the plugin
loader's hash and signature policies for the required trust boundary. Capture
can observe a mixture of concurrent source writes; admission validates the
resulting frozen bytes. The kernel, native loader, host configuration and
native dependencies remain trusted.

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
retry cleanup. Some pinned images require ownership until process exit.

The regression suite uses a public test-only signing seed. It is not a
publisher credential and must never be used to sign deployment artifacts.
