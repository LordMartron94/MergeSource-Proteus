# 0001. Bind admission and native loading to one immutable image

## Status
Proposed draft for Mr. Hoorn to place/finalize in Proteus `adr/`; recheck ID.

## Context and Problem Statement
Proteus currently validates a source-backed mapping, then calls dlopen on the
original name. Renaming or editing the source can change which bytes execute
after admission. Constructors run before dlopen returns, preventing repair by
post-load comparison.

## Decision Drivers
- Native execution must consume exactly the immutable image admission inspected.
- Preserve trust-policy choices and plugin ABI/signature formats.
- Respect Nexus ownership of foundational file operations.
- Make dependency-search and native-lifetime limits explicit.

## Considered Options
- Keep the source fd and load its procfs alias.
- Recheck hashes/stat immediately before native loading.
- Capture a sealed Nexus snapshot and load only its reserved descriptor alias.
- Replace the platform loader with a manual ELF loader.

## Decision Outcome
Select the sealed snapshot. PDynamicLibrary owns it and its read-only mapping;
all inspection, hashing and admission use its exact file length. Linux loads
only `/proc/self/fd/<snapshot-fd>` using RTLD_NOW/RTLD_LOCAL. The original source
path is diagnostic only. Failure cannot retry original-path loading. Public
Proteus signatures and policy defaults remain unchanged; both low-level and
plugin-level loading gain byte identity.

### Pros and Cons of the Options
A retained source fd fixes name replacement but permits in-place mutation and
truncation. Rechecks reduce a window without closing it. The sealed copy closes
both source races, at the cost of copy latency, backing memory and retained fd.
A manual loader offers control over more linkage behavior but requires a much
larger relocations/TLS/ABI implementation and assurance effort.

## Consequences
Nexus must provide its executable-snapshot capability first. Keep platform
structural inspection usable by signing/sealing tools without native loading.
Normal dependency resolution remains a host trust assumption; authenticating
transitive dependencies is outside this fix. Old-source `$ORIGIN` sibling
packaging is not preserved, and no search-path mutation or unsafe fallback is
introduced to simulate it. Test and document that compatibility change.

Descriptors remain reserved while the loader retains their names. After native
close, a supported RTLD_NOLOAD retirement probe retains a reference and returns
an unload error if the image is still resident. Existing retry/pending-cleanup
ownership keeps its snapshot alive. Pinned images may retain memory/fd for the
process lifetime; this explicit footprint cost prevents alias reuse against an
old image. Verify probe reference accounting and NODELETE behavior on the
supported libc. No new concurrency or sandbox guarantee is implied.

## Related Decisions
Nexus `adr/0016-executable-file-snapshots` owns the required capture API. The final
record links its repository-local updated DESIGN.md and the regression cases.
