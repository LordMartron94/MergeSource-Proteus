# Authenticate plugins by default, confine them on request

A loaded plugin can do anything its host can, so a signature check says who
wrote it and that it is intact, never that it is safe. A zeroed loader
configuration therefore admits only plugins authorised by a trusted signer or a
trusted hash, and confinement is a separate choice the host makes per plugin, by
running that plugin in another process behind the same interfaces.

## Considered Options

- **Accept anything unless the host asks for checks.** Easier first use, but a
  host that configures nothing runs unsigned code.
- **Confine inside the host process.** Code that shares the host's memory cannot
  be reliably restrained.
- **Confine every plugin.** Hosts that trust their plugins would pay for
  cross-process calls and lose ordinary pointers.

## Consequences

Sandboxed functions are limited to what can cross a process boundary and must
report failure, because the plugin can die during a call.
