# Leave an interface the host never declared for start to decide

A host that admits a plugin and starts it later can connect it to another plugin
in between, over an interface the host has no declaration of. Admission therefore
lets through a required interface the host has neither offered nor required, and
start refuses the plugin, before any of its code runs, if it is still not
connected. Every other refusal is made at admission as a load makes it, and a
load, which leaves no time to connect, still refuses this one before the native
load.

## Considered Options

- **Refuse at admission, as a load does.** Keeps one rule, but then no plugin
  that requires another plugin's interface could ever be admitted.
- **Have the host declare each such interface.** A plugin library does not have
  the headers of the plugins it loads, so it has nothing to declare.

## Consequences

An admitted plugin is not yet known to have everything it requires, so a host
that must know before starting anything reads its declared interfaces.
