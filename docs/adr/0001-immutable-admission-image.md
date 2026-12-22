# Admit and load plugins from one immutable image

Proteus validated a mapping of the source file and then called `dlopen` on its
path, so renaming or editing the file could change which bytes executed, and
constructors run before any later comparison could stop them. We capture the
file into a sealed Nexus executable snapshot, inspect only that snapshot, and
load only its `/proc/self/fd` alias, with no fallback to the source path.

## Considered Options

- **Keep the source descriptor and load its alias.** Stops path replacement but
  not in-place edits or truncation.
- **Recheck hashes or `stat` before loading.** Narrows the window without
  closing it.
- **Replace the platform loader with our own ELF loader.** Controls linkage
  fully, at a far larger implementation and assurance cost for relocations,
  TLS and ABI.

## Consequences

- Each live image costs a file copy, memory-backed storage and a descriptor.
  Callers bound the accepted file size.
- The copy does not inherit mount flags, so a file on a `noexec` mount is
  refused unless the caller sets `allow_noexec_source`.
- The native loader matches names before it opens a descriptor, so loading is
  refused when a resident image already uses the alias.
- A descriptor stays reserved until a no-load probe confirms the image is gone.
  A pinned image keeps it until process exit, and the plugin loader takes over
  such a plugin so that destroying it still succeeds.
- Dependencies are resolved by the native loader and are not authenticated.
  `$ORIGIN` layouts relative to the source directory no longer resolve.

The capture primitive is Nexus `docs/adr/0016-executable-file-snapshots`.
