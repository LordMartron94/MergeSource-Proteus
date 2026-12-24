# Proteus

Proteus is a C library for applications that load plugins. The application (the
host) and each plugin state which functions they offer and expect. Proteus
checks that the plugin file is one the host trusts and that both sides agree,
before any plugin code runs. A host can also stop there, read what the plugin
declares, and start it later, or first connect it to a running plugin so that one
calls the other. It can then replace a running plugin with a newer build and keep
the old one if that fails.

**A plugin that is loaded can do anything the host can.** This release
authenticates plugins and does not confine them. Read the
[threat model](docs/threat-model.md) before loading code you did not write.

Linux only, with GCC or Clang.

## Quickstart

This builds Proteus and an example host and plugin, signs the plugin with a key
you generate, and runs it. Install the packages listed under
[Dependencies and build](#dependencies-and-build) first.

In a new, empty directory, fetch Proteus and the two libraries it uses:

```sh
git clone --branch public https://github.com/LordMartron94/MergeSource-Nexus.git nexus
git clone --branch public https://github.com/LordMartron94/MergeSource-Echo.git echo
git clone --branch public https://github.com/LordMartron94/MergeSource-Proteus.git proteus
```

Save this as `CMakeLists.txt` in that directory, beside the three checkouts:

```cmake
cmake_minimum_required(VERSION 3.20)
project(BuildProteus LANGUAGES C)
include(CTest)
add_subdirectory(nexus)
add_subdirectory(echo)
add_subdirectory(proteus)
```

Build the examples:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DPROTEUS_BUILD_EXAMPLES=ON
cmake --build build --parallel 4 --target proteus_examples
```

Make a signing key, which is 32 random bytes that only you can read, and sign
the plugin with it:

```sh
(umask 077 && head -c 32 /dev/urandom > author.seed)
build/proteus/proteus_sign build/proteus/examples/greeter_plugin.so author.seed
```

Run the host, giving it the plugin and the public half of the key:

```sh
build/proteus/examples/greeter_host build/proteus/examples/greeter_plugin.so \
  "$(build/proteus/proteus_sign --public-key author.seed)"
```

Among Proteus's log lines you should see:

```
plugin says: greeter loaded
plugin says: Hello, world!
plugin says: greeter unloaded
```

Leave out the signing step, or pass another key, and the host refuses the
plugin without running any of it.

The second example replaces a running plugin and carries its state across. Its
two plugins are `counter_1.so` and `counter_2.so`:

```sh
build/proteus/proteus_sign build/proteus/examples/counter_1.so author.seed
build/proteus/proteus_sign build/proteus/examples/counter_2.so author.seed
build/proteus/examples/counter_host build/proteus/examples/counter_1.so \
  build/proteus/examples/counter_2.so \
  "$(build/proteus/proteus_sign --public-key author.seed)"
```

It prints totals of 5, 10 and 15: the count survives the replacement, and an
attempt to go back to the older build is refused.

## Dependencies and build

Proteus uses [Nexus](https://github.com/LordMartron94/MergeSource-Nexus)
(platform services, hashing, signatures) and
[Echo](https://github.com/LordMartron94/MergeSource-Echo) (logging). Nexus
fetches stb, xxHash, BLAKE3 and Argon2 during configuration, so the first
configure needs network access.

On Debian 12, run `sudo apt install build-essential cmake git libssl-dev`.
Other Linux systems need C and C++ compilers, CMake 3.20+, Git and OpenSSL 3
development files. The tests also need Python 3.

The clone and `CMakeLists.txt` steps of the quickstart are the standalone
setup. To build only the library:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4 --target proteus
```

To build and run the tests:

```sh
cmake -S . -B build -DPROTEUS_BUILD_TESTS=ON
cmake --build build --parallel 4
ctest --test-dir build -R proteus --output-on-failure
```

CMake consumers link `Proteus::Proteus` in a host and `Proteus::PluginAPI` in a
plugin. `proteus_sign` is built unless `PROTEUS_BUILD_TOOLS` is `OFF`.

Proteus needs executable, sealable memory files (`memfd_create`) and `/proc`
mounted.

## Documentation

- [Host guide](docs/host-guide.md): loading, trust, versions, replacement.
- [Plugin guide](docs/plugin-guide.md): writing, building and signing a plugin.
- [Threat model](docs/threat-model.md): what is and is not protected.
- [Security policy](SECURITY.md): how to report a vulnerability.
- [Design](DESIGN.md), [glossary](GLOSSARY.md) and
  [decision records](docs/ADR-INDEX.md).
- `proteus.h` and `proteus_plugin_api.h` document every function and macro.
- `examples/` holds the two programs above, to copy from.

## Licence

MIT. See [LICENSE](LICENSE).

## API reference

The [API reference](docs/api/README.md) is generated from the public headers. To read it in a browser, run
this from the Proteus directory and open the address it prints. It needs Python 3.9 or later and no packages.

```sh
python3 docs/api/serve.py
```
