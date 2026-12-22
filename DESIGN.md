# Proteus

## System Design

Proteus owns the admission, linkage, lifecycle and replacement of dynamically
loaded executable modules. This blueprint records that boundary; the initial
library provides the standard runtime while module contracts remain to be designed.

### 1. System/Environment Distinction

Proteus owns the decisions and state that determine whether an executable module
may join a running host, how it is linked, and how its lifetime and replacement
are managed. Hosts supply candidate modules and their requirements. Module code
owns its application behavior; the host owns application policy and scheduling.

Nexus supplies foundational memory, platform and file services. Echo supplies
the borrowed logging runtime. Platform loading primitives belong behind Nexus's
platform boundary as required; Proteus owns the module-level admission and
lifetime rules built upon those primitives.

### 2. Operational Code (Binary Distinction)

`admitted / rejected`. Proteus evaluates candidate executable modules against
the host's requirements. Admission is the boundary through which a candidate
can participate in the host's linked module population.

### 3. System Programs (Rules and Routines)

The library's responsibilities are admission, linkage, lifecycle and replacement.
ABI compatibility rules, dependency resolution, lifecycle transitions, in-flight
call handling, and replacement/state-transfer contracts require subsequent design.
The scaffold establishes none of those mechanisms implicitly.

The standard runtime borrows an Echo runtime and optional parent system. It owns
its registered Echo system and context, releases them on destruction, and must
be destroyed before the borrowed Echo runtime.

### 4. Internal Differentiation

Admission, linkage, lifecycle and replacement are the conceptual responsibilities
within Proteus. Their implementation boundaries will follow the eventual module
contracts. Initially, `src/p_runtime.c` owns runtime construction, destruction and
access to Echo bindings; `src/p_internal.h` contains its private representation.

### 5. Autopoietic Execution (Internal Communication)

Module identity, linkage state, lifecycle state and replacement outcomes will be
Proteus-owned internal information. Their representations and transitions remain
open. The initial runtime retains only its Echo bindings and introduces no module
registry, background thread or automatic loading process.

### 6. Structural Coupling (API and Interfaces)

`proteus.h` is the single public interface. The initial API exposes an opaque
`ProteusRuntime` and the standard Echo-binding lifecycle/accessor functions.
Future module APIs must make module ownership, borrowed executable references,
admission failures and replacement outcomes explicit.

Proteus is a shared C library with Nexus and Echo dependencies. Consumers link
`Proteus::Proteus` through CMake. File names use the `p_` prefix;
public functions use `proteus_`.

## Admission and native-image identity

The low-level dynamic-library owner retains a Nexus executable snapshot, its
read-only mapping and the platform loader state. Capture completes before ELF
parsing. All plugin admission checks inspect this mapping, and Linux native
loading uses only the snapshot's reserved `/proc/self/fd/<descriptor>` alias.
The native loader matches that name against resident objects first, so a load is
refused when a resident image already uses it.
The original pathname is diagnostic information after capture.

The signing tool passes no executable binding to the internal ELF
inspector. It can inspect its staged writable bytes but cannot load them
through that inspector. No production test hooks or plugin ABI changes are
introduced.

Destruction consumes resources in phases: retire the native image, unmap the
inspection view, release platform state, then consume the snapshot handle.
Failures retain the owning object for cleanup retries. A close error still
consumes a Nexus handle, so retries must not close it again. A resident-image
probe retains at most one native reference across retries. Alias reuse is
allowed only after retirement is confirmed; pinned images keep their alias.

A loader's dependency list is checked against the needed and filter names in the
image, after authentication and before loading. An image whose dynamic table the
native loader could locate differently is refused.

Dependencies remain the native loader's responsibility and are outside the
snapshot's authentication boundary. Source-directory `$ORIGIN` semantics do
not survive snapshot loading. See
[0001](docs/adr/0001-immutable-admission-image.md) for alternatives and limits.
