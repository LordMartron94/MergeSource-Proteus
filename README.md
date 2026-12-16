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
