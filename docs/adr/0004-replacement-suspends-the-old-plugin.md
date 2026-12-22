# Replace a plugin by suspending it, with state carried as bytes

A replacement is admitted and checked while the old plugin runs. The old plugin
then suspends, releasing exclusive resources and returning versioned bytes; the
new one loads from them, and the old one resumes if that fails. The host owns the
function tables Proteus overwrites and ensures no call is in progress, so calls
cost a function pointer and take no lock.

## Considered Options

- **Pass the old `user_data` pointer across.** Faster, but breaks when a layout
  changes or the state points into the old image.
- **Load the new plugin before suspending the old.** Both would compete for
  ports, files and other exclusive resources.
- **Let Proteus track calls in progress.** Puts synchronisation on every call.
