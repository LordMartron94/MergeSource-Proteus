# Architecture decision index

## Plugin admission and loading

- [0001](adr/0001-immutable-admission-image.md): Admit and load plugins from one immutable image
- [0005](adr/0005-admission-defers-an-undeclared-interface.md): Leave an interface the host does not offer for start to decide

## Plugin-to-plugin interfaces

- [0005](adr/0005-admission-defers-an-undeclared-interface.md): Leave an interface the host does not offer for start to decide

## Trust and confinement

- [0002](adr/0002-authenticate-by-default-confine-on-request.md): Authenticate plugins by default, confine them on request

## Contracts and replacement

- [0003](adr/0003-interfaces-are-macro-lists-checked-before-execution.md): Declare interfaces as macro lists and check them before execution
- [0004](adr/0004-replacement-suspends-the-old-plugin.md): Replace a plugin by suspending it, with state carried as bytes
