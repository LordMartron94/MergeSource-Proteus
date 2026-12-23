# Threat model

**Proteus authenticates plugins. It does not confine them.** A loaded plugin
runs in the host process with all of its memory, files and network access. A
signature or trusted hash says who is responsible for the code, or which exact
file it is, and never that the code is safe. A plugin that crashes or hangs
takes the host with it.

## What is protected

With the default, zeroed configuration:

- A file that neither a trusted signer signed nor a trusted hash names is
  refused before its code runs, constructors included.
- A change to a signed file, anywhere in it, breaks the signature.
- A signer trusted for one identifier or namespace cannot authorise a plugin
  outside it.
- The bytes that were checked are the bytes that run. Proteus copies the file
  into a sealed memory file, inspects that copy and loads it. Renaming or
  editing the source afterwards has no effect.
- A missing interface, an unaccepted version or a mismatched schema is refused
  before plugin code runs.

## What is trusted

The kernel, the native dynamic loader, the host process and its configuration
and environment, everything the plugin links against, and every signer you
register.

## What is not protected

### Trust

- Code from a signer you trust runs unrestricted. A stolen key is a trusted
  signer until you remove it.
- Old signed builds stay loadable. Loading has no notion of "latest"; exclude
  flawed versions with `proteus_plugin_loader_plugin_constraint_set`. The
  downgrade refusal applies to replacement only.
- Removing a signer or hash does not unload running plugins. Proteus keeps no
  revocation list and nothing on disk, and signatures do not expire. The same
  holds for a plugin that is admitted and not yet started: it can still be
  started until you destroy it.
- `allow_unauthenticated` admits any well-formed plugin, so any file the host
  can be made to open runs with the host's rights.
- The low-level `proteus_dynamic_library_*` functions authenticate nothing.

### Native dependencies

- The allowlist checks **names, not contents**. An allowed name says nothing
  about which file the native loader finds for it, what that file does or what
  it depends on in turn. Dependencies are not part of the signature.
- It reads only the plugin's own entries, and cannot stop a plugin from opening
  a library while it runs.
- It **does not cover every hostile ELF layout**. With a list set, Proteus
  refuses ambiguous dependency entries and loadable segments that are out of
  order or share a memory page, since a later one would replace what was read.
  These are the cases it knows. A file built to make the native loader read
  something other than what Proteus read by another route, such as a different
  loader behaviour, may still pass. Do not rely on the list against a signer you
  distrust.
- Without a list there is no such check, and what Proteus reads from the file,
  interface records included, need not be what is in memory after loading.

### Interface checks

These catch honest mismatches between a host and a plugin. They do not prove
that a plugin behaves as declared: the plugin's author writes the declarations.

- Functions are matched **by position**. When a version constraint accepts
  another major version, tables that do not begin the same way are only caught
  by the schema comparison, and otherwise calls go to the wrong function.
- Outside `pedantic_mode`, schemas are compared only when both sides have them.
- Checks **compare type spellings**, sizes and parameter counts. Two different
  types with the same name and size pass. A struct's layout is compared only
  when both sides list its fields; an opaque type is compared by name alone.

### Running code

- Nothing is checked at call time. Arguments, pointers and buffer lengths are
  between the two sides.
- Callbacks have no time limit.
- A replacement while a call is in progress leaves that call running in code
  that may be unloaded. Preventing it is the host's job.
- State bytes go from the old plugin to the new one unexamined.

### Parsing untrusted files

Proteus parses the ELF structure, metadata and signature record of a file
**before** it can authenticate it, inside the host process. A bug in that
parser is reachable by anyone who can supply a file. `maximum_image_size` limits
the memory a candidate file takes (256 MiB by default).

### Signing

`proteus_sign` reads an unencrypted 32-byte seed from disk. Protecting it, and
getting public keys to hosts, is up to you.

## Later

Running selected plugins in a separate, restricted process is planned and not
part of this release. See
[decision 0002](adr/0002-authenticate-by-default-confine-on-request.md).
