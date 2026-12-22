# Proteus

Proteus owns the admission, linkage, lifecycle and replacement of dynamically
loaded executable modules.

The initial scaffold provides the standard Echo-backed runtime. Module admission,
ABI/linkage contracts, lifecycle transitions and replacement mechanics remain
open for subsequent design.

The public interface is `proteus.h`. See [DESIGN.md](DESIGN.md) for the library
boundary and dependency responsibilities.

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
	- The hash mechanism does not ultimately prevent malicious code from executing if the plugin-author wrote it, however, it does prevent malicious code being injected in the binary without altering the hash.

TODO: Fix TOCTOU vulnerablity
