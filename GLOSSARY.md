# Proteus

Proteus lets an application load plugins it can trust, and agree with each one on
what the two may call.

## Language

**Host**:
The application that embeds Proteus and loads **Plugins**.
_Avoid_: Client, application (when the role matters)

**Plugin**:
A unit of executable code that a **Host** admits and runs, with a declared
identity, version and **Interfaces**. It is a **Dynamic library** plus these
contracts.
_Avoid_: Module, extension

**Dynamic library**:
The platform's native loadable code, with no identity or contract of its own.
_Avoid_: Library (which suggests an API to link against)

**Image**:
The frozen bytes of a candidate, which are both what is checked and what runs.
_Avoid_: Snapshot, copy

**Admission**:
Deciding from an **Image** alone whether a **Plugin** may run. An admitted
**Plugin** has run no code until it is started.
_Avoid_: Preload, registration

**Interface**:
A named, versioned set of functions that one side of the **Host** and **Plugin**
pair provides and the other requires.
_Avoid_: API table, vtable

**Connection**:
One **Plugin**'s required **Interface** served by what another **Plugin**
provides, where the **Host** has no declaration of that **Interface**. The one
that requires is the consumer, the other the provider.
_Avoid_: Binding (which fills a table of the **Host**), link

**Function schema**:
The declared parameter and return types of a function in an **Interface**, used
to check that both sides mean the same signature.
_Avoid_: Signature (which means the cryptographic proof of a **Plugin**'s author)

**Version constraint**:
A statement of which versions of an **Interface** or **Plugin** are acceptable.

**Replacement**:
Exchanging a running **Plugin** for another **Image** of the same identity, so
that the **Host** is left with either the old one or the new one working.
_Avoid_: Hot reload, hot swap (informal only)

**Trusted signer**:
An author key the **Host** accepts for a **Plugin** identifier or a namespace of
identifiers.
_Avoid_: Publisher key

**Trusted hash**:
The digest of exact **Image** bytes that the **Host** accepts for one **Plugin**
version.

**Sandbox**:
A confinement the **Host** chooses for a particular **Plugin**, limiting what its
code can reach beyond the **Interfaces** it was given.
_Avoid_: Isolation
