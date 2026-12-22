# Declare interfaces as macro lists and check them before execution

C cannot inspect its own signatures, so each interface is written once as a
macro list that generates both the function table and its schema. A plugin's
declarations are flat data without pointers, so Proteus reads them from the
admitted image and refuses a mismatch before any plugin code, including a
constructor, has run.

## Considered Options

- **A generator that parses headers.** Keeps ordinary C declarations but adds a
  build step and a parser to trust.
- **Hand-written schema tables.** Can drift from the functions they describe.
- **Exchange declarations after loading.** Simpler, but plugin code has run by
  the time a mismatch is found.
