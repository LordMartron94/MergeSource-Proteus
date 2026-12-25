# proteus_plugin_api.h

Generated from the public headers; do not edit.

what a plugin needs, and what hosts and plugins share: versions,
interfaces and the plugin declaration.

**Layer:**

above Nexus. Plugins include this header; hosts include proteus.h, which
includes it.

**See:**

DESIGN.md, docs/plugin-guide.md,
docs/adr/0003-interfaces-are-macro-lists-checked-before-execution

### `PROTEUS_ABI_VERSION`, `PROTEUS_METADATA_VERSION`

```c
#define PROTEUS_ABI_VERSION      NEXUS_VERSION_PACK(1, 0, 2, 0)
#define PROTEUS_METADATA_VERSION 1U
```

the binary contract between a plugin and the loader.

A plugin loads only into a host built with the same PROTEUS_ABI_VERSION.

### `PROTEUS_PLUGIN_NAME_LENGTH_MAX`, `PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX`

```c
#define PROTEUS_PLUGIN_NAME_LENGTH_MAX       127U
#define PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX 127U
```

longest plugin name and identifier, terminator not counted.

### `PROTEUS_PLUGIN_METADATA_SYMBOL`, `PROTEUS_PLUGIN_DESCRIPTOR_SYMBOL`, `PROTEUS_PLUGIN_INTERFACES_SYMBOL`

```c
#define PROTEUS_PLUGIN_METADATA_SYMBOL   "proteus_plugin_metadata"
#define PROTEUS_PLUGIN_DESCRIPTOR_SYMBOL "proteus_plugin_descriptor"
#define PROTEUS_PLUGIN_INTERFACES_SYMBOL "proteus_plugin_interfaces"
```

the symbols Proteus looks up in a plugin image.

### `PROTEUS_INTERFACE_SYMBOL_PREFIX`

Followed by the interface's C name.

```c
#define PROTEUS_INTERFACE_SYMBOL_PREFIX "proteus_interface_"
```

### `PROTEUS_INTERFACE_IDENTIFIER_LENGTH_MAX`, `PROTEUS_INTERFACE_NAME_LENGTH_MAX`, `PROTEUS_INTERFACE_FUNCTIONS_MAXIMUM`

```c
#define PROTEUS_INTERFACE_IDENTIFIER_LENGTH_MAX 127U
#define PROTEUS_INTERFACE_NAME_LENGTH_MAX       63U
#define PROTEUS_INTERFACE_FUNCTIONS_MAXIMUM     256U
```

the limits of one interface's identifier, C name and functions.

An identifier is e.g. "app.log" and a C name e.g. AppLog.

### `PROTEUS_SCHEMA_TEXT_CAPACITY`

```c
#define PROTEUS_SCHEMA_TEXT_CAPACITY 64U
```

room for a type spelling or name in a schema, terminator included.

### `PROTEUS_INTERFACE_SCHEMA_ENTRIES_MAXIMUM`

```c
#define PROTEUS_INTERFACE_SCHEMA_ENTRIES_MAXIMUM 4096U
```

most schema entries of one interface, the ending one not counted.

### `PROTEUS_PLUGIN_INTERFACES_MAXIMUM`

```c
#define PROTEUS_PLUGIN_INTERFACES_MAXIMUM 64U
```

most required and provided interfaces of one plugin, together.

## VERSIONS

### `PROTEUS_VERSION`

```c
#define PROTEUS_VERSION(major, minor, patch) NEXUS_VERSION_PACK(0, major, minor, patch)
```

PROTEUS_VERSION packs a plugin or interface version.

A constant expression, and the only way versions are written.

### `PROTEUS_VERSION_EXCLUSIONS_MAXIMUM`

```c
#define PROTEUS_VERSION_EXCLUSIONS_MAXIMUM 8U
```

most excluded versions of one constraint.

### `PVF_COMPATIBLE`

```c
typedef enum ProteusVersionForm {
  PVF_COMPATIBLE = 1, /* at least minimum, with the same major version */
  PVF_EXACT,          /* minimum only */
  PVF_MINIMUM,        /* at least minimum */
  PVF_RANGE           /* from minimum to maximum, both included */
} ProteusVersionForm;
```

ProteusVersionForm, how a constraint compares a version.

### `ProteusVersionConstraint`

```c
typedef struct ProteusVersionConstraint {
  uint32 form;
  uint32 excluded_count;

  NexusSemanticVersion minimum;
  NexusSemanticVersion maximum;
  NexusSemanticVersion excluded[PROTEUS_VERSION_EXCLUSIONS_MAXIMUM];
} ProteusVersionConstraint;
```

ProteusVersionConstraint, which versions are acceptable.

Plain data without pointers.

**Fields:**

- `form` a ProteusVersionForm; zero is not a form
- `excluded_count` used entries of excluded, at most PROTEUS_VERSION_EXCLUSIONS_MAXIMUM
- `minimum` the version the form compares with
- `maximum` PVF_RANGE only
- `excluded` versions refused even when the form accepts them
- The macros below are braced constants. The ones ending in \_EXCLUDING count the
- versions they are given.

### `PROTEUS_VERSION_COMPATIBLE`, `PROTEUS_VERSION_EXACT`, `PROTEUS_VERSION_MINIMUM`, `PROTEUS_VERSION_RANGE`

```c
#define PROTEUS_VERSION_COMPATIBLE(version) {PVF_COMPATIBLE, 0U, (version), 0U, {0U}}
#define PROTEUS_VERSION_EXACT(version)      {PVF_EXACT, 0U, (version), 0U, {0U}}
#define PROTEUS_VERSION_MINIMUM(version)    {PVF_MINIMUM, 0U, (version), 0U, {0U}}
#define PROTEUS_VERSION_RANGE(low, high)    {PVF_RANGE, 0U, (low), (high), {0U}}
```

braced constants for the four forms, without exclusions.

### `PROTEUS_VERSION_COMPATIBLE_EXCLUDING`, `PROTEUS_VERSION_MINIMUM_EXCLUDING`, `PROTEUS_VERSION_RANGE_EXCLUDING`

```c
#define PROTEUS_VERSION_COMPATIBLE_EXCLUDING(version, ...) ...
#define PROTEUS_VERSION_MINIMUM_EXCLUDING(version, ...) ...
#define PROTEUS_VERSION_RANGE_EXCLUDING(low, high, ...) ...
```

braced constants of three forms with 1 to 8 excluded versions.

Exact has no such form: excluding from one version leaves nothing or changes
nothing.

```text
  ProteusVersionConstraint constraint =
      PROTEUS_VERSION_MINIMUM_EXCLUDING(PROTEUS_VERSION(1, 0, 0), PROTEUS_VERSION(1, 2, 0));
```

## STATIC METADATA

### `ProteusPluginMetadata`

```c
typedef struct ProteusPluginMetadata {
  uint32 metadata_version;
  uint32 metadata_size;

  NexusSemanticVersion proteus_abi_version;
  NexusSemanticVersion plugin_version;

  char plugin_name[PROTEUS_PLUGIN_NAME_LENGTH_MAX + 1U];
  char plugin_identifier[PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U];
} ProteusPluginMetadata;
```

ProteusPluginMetadata, a plugin's identity.

It is read from the image before the image is loaded.

written by PROTEUS_PLUGIN_DEFINE and covered by the signature.

## RUNTIME DESCRIPTOR

### `ProteusState`

```c
typedef struct ProteusState {
  const byte *data;
  uint_large  size;
  uint32      version;
} ProteusState;
```

ProteusState, the state a plugin carries across a replacement.

**Ownership:**

data stays owned by the plugin that returned
it and must stay valid until that plugin is unloaded or resumed. The
successor's load is given a copy, valid during that call.

version is the plugin's own: a load that does not know it returns an error,
and the old plugin resumes. data may be NULL only when size is 0.

ProteusPluginLoadFn and its siblings, a plugin's lifecycle callbacks.

Every callback returns NEXUS_PROGRAM_ERROR_SUCCESS() or a Nexus error;
returning NULL counts as a failure. load gets a NULL state on a first load, and
when the plugin it replaces has no suspend. suspend releases what the successor needs
to claim; returning an error means the plugin is still running. resume takes
it back. unload must accept a suspended instance.

**Ownership:** user_data is the plugin's own; Proteus only passes it back.

**Thread-safety:** called on the thread that called the loader operation.

### `ProteusPluginLifecycle`

```c
typedef struct ProteusPluginLifecycle {
  ProteusPluginLoadFn    *load;
  ProteusPluginUnloadFn  *unload;
  ProteusPluginSuspendFn *suspend;
  ProteusPluginResumeFn  *resume;
} ProteusPluginLifecycle;
```

ProteusPluginLifecycle, a plugin's callbacks. load and unload may be
NULL; suspend and resume are both set or both NULL.

Without load a plugin loads successfully and its user_data is NULL. Without
unload nothing is called before the image is unloaded. A plugin without load
cannot take over state: replacing a plugin that suspends with a state size
above zero by one is refused, and the old plugin resumes.

### `ProteusPluginDescriptor`

```c
typedef struct ProteusPluginDescriptor {
  const ProteusPluginLifecycle *lifecycle;

  /* The import and export variables, in the order of the interface records. */
  void *const *tables;
  uint_large   table_count;
} ProteusPluginDescriptor;
```

what Proteus reads once the image is loaded.

Written by PROTEUS_PLUGIN_DEFINE.

## PLUGIN FAILURE

### `PROTEUS_ERROR_LIBRARY_IDENTIFIER`

```c
#define PROTEUS_ERROR_LIBRARY_IDENTIFIER NEXUS_PROGRAM_ERROR_LIBRARY_IDENTIFIER_CREATE('P', 'R', 'T', 'S')
```

### `PROTEUS_PLUGIN_ERROR_LIST`

```c
#define PROTEUS_PLUGIN_ERROR_LIST(X, library, facility) X(PROTEUS_PLUGIN_REPORTED_FAILURE, 0U, 1U, library, facility)
```

### `PROTEUS_PLUGIN_FAILURE`

```c
#define PROTEUS_PLUGIN_FAILURE(message) NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_PLUGIN_REPORTED_FAILURE, "%s", (message))
```

PROTEUS_PLUGIN_FAILURE, a callback's failure with a message.

The host logs the message and returns an error of a code of its own, so a
plugin needs no error codes. That error's message ends with this one, cut
short when both do not fit a Nexus error message. NULL also counts as a
failure and says nothing. It links the plugin against Nexus, as
NEXUS_PROGRAM_ERROR_SUCCESS does.

```text
  return PROTEUS_PLUGIN_FAILURE("unknown state version");
```

**Ownership:** message is read during the call. The error is Nexus's.

## SYMBOL EXPORT

### `PROTEUS_PLUGIN_LINKAGE`

```c
#define PROTEUS_PLUGIN_LINKAGE extern "C"
```

how PROTEUS_PLUGIN_DEFINE exports the symbols Proteus looks up.

### `PROTEUS_PLUGIN_EXPORT`

```c
#define PROTEUS_PLUGIN_EXPORT PROTEUS_PLUGIN_LINKAGE __declspec(dllexport)
```

### `PROTEUS_PLUGIN_HIDDEN`

```c
#define PROTEUS_PLUGIN_HIDDEN __attribute__((visibility("hidden")))
```

## INTERFACES

PROTEUS_INTERFACE_DEFINE writes an interface's table type and schema
from one list of its functions.

An interface is written once, as a list macro in a header the host publishes and
both sides include:

```text
  #define LOG_FUNCTIONS(F, I) F(I, void, write, int32, level, const char *, text)
  PROTEUS_INTERFACE_DEFINE(AppLog, "app.log", 1, 0, LOG_FUNCTIONS, PROTEUS_NO_TYPES)
```

The list takes the entry macro F and the interface name I, and passes I first to
every entry. An entry is then the return type, the function name and up to 8
type, name pairs. Array and function pointer types are typedef'd first. The
definition takes no semicolon and generates

```text
  typedef struct AppLog {
    void *context;                                      the provider's pointer
    void (*write)(void *context, int32 level, const char *text);
  } AppLog;
```

one function per entry, named after the interface and the entry,

```text
  AppLog_write(const AppLog *table, int32 level, const char *text)
```

and proteus_interface_AppLog, the flat record of identifier, version, function
count and schema that Proteus compares before any plugin code runs. A later
minor version only appends functions.

AppLog_write(&log, 1, "x") is log.write(log.context, 1, "x") and returns what
that returns. It checks nothing: a function the other side lacks is NULL in the
table, so test log.write != NULL before calling it.

These names must be free. Proteus's own are Name_import and Name_export, so no
function may be named import or export. Write a void return as void itself, not
as a typedef of it, and no parameter may be named proteus_table.

The last argument lists the types of the interface that are not scalars. A struct
whose layout is to be compared gets its own list of fields, each naming the
struct again; a type whose contents are private is opaque:

```text
  #define RECT_FIELDS(M) M(Rect, float, width) M(Rect, float, height)
  #define DRAW_TYPES(STRUCT, OPAQUE) STRUCT(Rect, RECT_FIELDS) OPAQUE(Canvas)
```

Name a type by what is left of its spelling without const, volatile, struct,
union, enum and \*. pedantic_mode requires every name that is not a C or Nexus
scalar to be listed, because Proteus has only the spelling: typedefs of scalars,
of arrays and of function pointers, and enums, are listed as opaque.

Function schemas are compiled in unless PROTEUS_SCHEMAS is defined as 0 before
this header is included. That leaves out the signatures only: the type list
stays, so struct layouts are still compared. Spellings are compared without
their whitespace.

### `PROTEUS_SCHEMAS`

```c
#define PROTEUS_SCHEMAS 1
```

PROTEUS_SCHEMAS as 0 leaves function schemas out of the build.

### `ProteusInterfaceDeclaration`

```c
typedef struct ProteusInterfaceDeclaration {
  uint32 record_size; /* bytes of the whole record, the schema entries included */
  uint32 function_count;

  NexusSemanticVersion version;

  char identifier[PROTEUS_INTERFACE_IDENTIFIER_LENGTH_MAX + 1U];
} ProteusInterfaceDeclaration;
```

ProteusInterfaceDeclaration, the head of an interface record.

Flat data that is read from a plugin image without loading it.

### `PSK_END`

```c
typedef enum ProteusSchemaKind {
  PSK_END = 0,   /* the last entry */
  PSK_FUNCTION,  /* name, return spelling and size; count parameters follow */
  PSK_PARAMETER, /* spelling and size */
  PSK_STRUCT,    /* name and size; count fields follow */
  PSK_FIELD,     /* name, spelling, size and offset */
  PSK_OPAQUE     /* name */
} ProteusSchemaKind;
```

ProteusSchemaKind, what one schema entry describes.

### `ProteusSchemaEntry`

```c
typedef struct ProteusSchemaEntry {
  uint32 kind; /* a ProteusSchemaKind */
  uint32 count;
  uint32 size;
  uint32 offset;

  char name[PROTEUS_SCHEMA_TEXT_CAPACITY];
  char spelling[PROTEUS_SCHEMA_TEXT_CAPACITY];
} ProteusSchemaEntry;
```

ProteusSchemaEntry, one entry of the schema that follows a declaration.

The functions in table order,
then the listed types, then PSK_END.
Fields a kind does not name are zero.

### `PROTEUS_NO_TYPES`, `PROTEUS_NO_INTERFACES`

```c
#define PROTEUS_NO_TYPES(STRUCT, OPAQUE)
#define PROTEUS_NO_INTERFACES(X)
```

the empty type list and the empty interface list.

### `PROTEUS_PROBE_void`

The statement of a wrapper: PROTEUS_CALL\_ for a void return, PROTEUS_RETURN\_
otherwise. The probe expands only when the whole return type is void, so void \*
returns a value.

```c
#define PROTEUS_PROBE_void()            ~, PROTEUS_CALL_
```

### `PROTEUS_INTERFACE_DEFINE`

```c
#define PROTEUS_INTERFACE_DEFINE(Name, identifier_, major, minor, FUNCTIONS, TYPES) ...
```

## PLUGIN IMPORTS AND EXPORTS

### `PROTEUS_OPTIONAL`

```c
typedef enum ProteusInterfacePresence {
  PROTEUS_OPTIONAL = 0,
  PROTEUS_REQUIRED = 1
} ProteusInterfacePresence;
```

ProteusInterfacePresence, whether a required interface may be absent.

PROTEUS_IMPORT_DEFINE and PROTEUS_EXPORT_DEFINE, a plugin's tables.

They define the variables of a plugin's required and provided interfaces.
A plugin lists its interfaces:

```text
  #define REQUIRES(R) R(AppLog, PROTEUS_REQUIRED, PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0)))
  #define PROVIDES(P) P(Greeter)
```

For each required interface it defines the variable AppLog_import, which Proteus
fills before load. Functions the host does not have are NULL, and everything is
NULL for an absent optional interface. Call them as
AppLog_write(&AppLog_import, 1, "x").
The host may serve an import with another plugin instead. Proteus then
rewrites it when that plugin is replaced, and zeroes it, a required one too,
when that plugin is unloaded. A plugin that can outlive its provider reads the
import at each call and checks the function for NULL first.

```text
  PROTEUS_IMPORT_DEFINE(AppLog);
```

For each provided interface it defines the variable Greeter_export, whose
context it may set until the host binds it.

```text
  PROTEUS_EXPORT_DEFINE(Greeter) = {NULL, greet};
```

### `PROTEUS_IMPORT_DEFINE`, `PROTEUS_EXPORT_DEFINE`

Not static: other translation units of the plugin may use them.

```c
#define PROTEUS_IMPORT_DEFINE(Name) PROTEUS_PLUGIN_HIDDEN Name Name##_import
#define PROTEUS_EXPORT_DEFINE(Name) PROTEUS_PLUGIN_HIDDEN Name Name##_export
```

### `PROTEUS_INTERFACE_REQUIRES`

```c
typedef enum ProteusInterfaceDirection {
  PROTEUS_INTERFACE_REQUIRES = 1,
  PROTEUS_INTERFACE_PROVIDES = 2
} ProteusInterfaceDirection;
```

the direction of one interface of a plugin.

### `ProteusPluginInterfaceUse`

```c
typedef struct ProteusPluginInterfaceUse {
  uint32 direction; /* a ProteusInterfaceDirection, in a field of fixed size */
  uint32 presence;  /* a ProteusInterfacePresence; requires only */

  ProteusVersionConstraint constraint; /* requires only */

  char name[PROTEUS_INTERFACE_NAME_LENGTH_MAX + 1U]; /* names the interface record */
} ProteusPluginInterfaceUse;
```

ProteusPluginInterfaceUse, one interface a plugin requires or provides.

A zeroed record ends the list.

## PLUGIN DECLARATION

### `PROTEUS_PLUGIN_SIGNATURE_SYMBOL`, `PROTEUS_SIGNATURE_FORMAT_VERSION`, `PROTEUS_SIGNATURE_ALGORITHM_ED25519`

```c
#define PROTEUS_PLUGIN_SIGNATURE_SYMBOL     "proteus_plugin_signature"
#define PROTEUS_SIGNATURE_FORMAT_VERSION    1U
#define PROTEUS_SIGNATURE_ALGORITHM_ED25519 1U
```

the signature record's symbol, format and algorithm.

### `ProteusPluginSignature`

```c
typedef struct ProteusPluginSignature {
  uint32 format_version;
  uint32 structure_size;
  uint32 algorithm;
  byte   public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];
  byte   signature[NEXUS_SIGNATURE_ED25519_SIZE];
} ProteusPluginSignature;
```

ProteusPluginSignature, the record proteus_sign fills in a built plugin.

The signature covers the whole file with the signature bytes themselves taken
as zero. Zero key and signature mean unsigned.

### `ProteusPluginSignatureSizeCheck`

```c
typedef char ProteusPluginSignatureSizeCheck[(NEXUS_SIZEOF(ProteusPluginSignature) == 108U) ? 1 : -1];
```

### `PROTEUS_PLUGIN_SIGNATURE_DEFINE`

```c
#define PROTEUS_PLUGIN_SIGNATURE_DEFINE() ...
```

an empty signature record; used by PROTEUS_PLUGIN_DEFINE.

### `PROTEUS_PLUGIN_METADATA_DEFINE`

Internal to PROTEUS_PLUGIN_DEFINE: the identity record and the signature.

```c
#define PROTEUS_PLUGIN_METADATA_DEFINE(name, identifier, version) ...
```

### `PROTEUS_PLUGIN_DEFINE`

```c
#define PROTEUS_PLUGIN_DEFINE(name, identifier, version, REQUIRES, PROVIDES, lifecycle) ...
```

define a plugin's identity, interfaces and lifecycle, once per plugin.

**Params:**

- `name, identifier` string literals
- `version` PROTEUS_VERSION(major, minor, patch)
- `REQUIRES` list macro of R(Name, presence, version constraint), or
  PROTEUS_NO_INTERFACES
- `PROVIDES` list macro of P(Name), or PROTEUS_NO_INTERFACES
- `lifecycle` a ProteusPluginLifecycle variable
