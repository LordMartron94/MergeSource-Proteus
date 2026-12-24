# Leave an interface the host does not offer for start to decide

A host that admits a plugin and starts it later can connect it to another plugin
in between, over an interface the host does not offer, whether or not the host
requires it. Admission therefore lets through a required interface the host has
not offered, and start refuses the plugin, before any of its code runs, if it is
still not connected. Every other refusal is made at admission as a load makes it,
and a load, which leaves no time to connect, still refuses this one before the
native load.

## Considered Options

- **Refuse at admission, as a load does.** Keeps one rule, but then no plugin
  that requires another plugin's interface could ever be admitted.
- **Have the host offer each such interface.** A plugin library does not have
  the headers of the plugins it loads, so it has nothing to offer.

## Consequences

An admitted plugin is not yet known to have everything it requires, so a host
that must know before starting anything reads its declared interfaces.
