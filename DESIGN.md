# Proteus design

The vocabulary is in [GLOSSARY.md](GLOSSARY.md), the decisions and the options
rejected in [docs/ADR-INDEX.md](docs/ADR-INDEX.md), and the limits in
[docs/threat-model.md](docs/threat-model.md).

## 1. System and environment

Proteus decides whether a file may become part of a running application, what
the two may call, and how one plugin is exchanged for another.

The host owns the trust decisions, the interfaces, when to load or replace, and
keeping calls out of the way. The plugin owns its behaviour and its state.
Proteus connects two plugins when the host asks it to. It does not choose which,
resolve dependencies or load order, watch files, store trust or restrict what
loaded code does.

Nexus supplies memory, files, executable snapshots, hashing and signatures.
Echo, borrowed from the host, carries the logs.

## 2. Operational code

Admitted or refused. A refusal happens as early as the information allows, and
everything decidable from the file's bytes is decided before the native loader
sees it.

## 3. Rules

- One immutable image is both checked and run.
- A zeroed configuration refuses unauthenticated plugins.
- Declarations are flat data without pointers, so they can be read without
  loading.
- A table is a context pointer followed by function pointers, matched by
  position. The function generated for each entry only calls through it.
- An interface's list passes the interface's name to every entry, so each entry
  expands on its own, by rules the C standard fully defines.
- A connection is checked from the two images and then behaves as a bound table:
  the provider's replacement rewrites it and its removal zeroes it.
- A replacement ends with the old plugin working or the new one; the exception
  is an old plugin that cannot resume, which is marked failed.
- Plugin state is never dropped silently: a successor without `load` is refused
  when the old plugin suspends with any.
- Misuse by the host asserts in Debug builds and is unchecked in Release. A bad
  plugin file is refused with an error in both.

A load runs in this order: capture, ELF structure, metadata and ABI version,
authentication, version constraint, successor rules (replacement only),
dependency names, interfaces and schemas, native load, lifecycle and table
checks, imports, `load`.

Admission is that order up to the native load, and start is the rest, preceded
by the interface and schema comparison again. A load is the two in one call.
Admission alone lets through a required interface the host does not offer,
which start then refuses unless it has been connected. Trust is decided at
admission only.

## 4. Internal parts

| File | Owns |
| --- | --- |
| `p_runtime.c` | the Echo system and context |
| `p_dynamic_library.c` | an image and its native lifetime |
| `p_dynamic_library_linux.c` | ELF inspection and native loading |
| `p_plugin_signature.c` | the signature record and the signed message |
| `p_plugin_contract.c` | reading interface records from an image |
| `p_plugin_schema.c` | comparing function and type schemas |
| `p_version.c` | version constraints |
| `p_plugin_loader.c` | policy, trust, binding, lifecycle and replacement |

`p_dynamic_library_stub.c` holds the unimplemented backend for other platforms.
`tools/p_sign.c` signs plugins.

## 5. Internal state

A loader holds its trust registries, constraints, allowed names, copies of the
offered tables, the required interfaces, the addresses of bound tables and which
plugin serves which import of which. A
plugin holds its image, metadata, lifecycle and interface uses. None of it is
persisted or shared between loaders, and there are no locks or threads.

The signature covers the whole file with the signature field zeroed, hashed
with SHA-256 under a domain string and signed with Ed25519.

A trusted call is a plain function pointer call: Proteus is not on the path.

## 6. Coupling

`proteus.h` is the host's interface and `proteus_plugin_api.h` the plugin's.
The public API does not name Linux; only the backend does, so other platforms
can be added behind it.

### Images on Linux

The file is captured into a sealed executable memory file before anything reads
it, and loaded only through `/proc/self/fd`. The native loader matches that
name against libraries already in the process first, so a load is refused when
one already uses it. A successful `dlclose` can leave an image resident;
Proteus probes for that and keeps the descriptor until the image is gone, or
until process exit for a pinned one. See
[0001](docs/adr/0001-immutable-admission-image.md).
