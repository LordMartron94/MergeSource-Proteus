#pragma once

#include <nexus.h>
#include <echo.h>

/*
Summary: what a plugin needs, and what hosts and plugins share: versions,
  interfaces and the plugin declaration.
Layer: above Nexus. Plugins include this header; hosts include proteus.h, which
  includes it.
See: DESIGN.md, docs/plugin-guide.md,
  docs/adr/0003-interfaces-are-macro-lists-checked-before-execution
*/

/*
Summary: the binary contract between a plugin and the loader.
Description:
  A plugin loads only into a host built with the same PROTEUS_ABI_VERSION.
*/
#define PROTEUS_ABI_VERSION      NEXUS_VERSION_PACK(1, 0, 2, 0)
#define PROTEUS_METADATA_VERSION 1U

/*
Summary: longest plugin name and identifier, terminator not counted.
*/
#define PROTEUS_PLUGIN_NAME_LENGTH_MAX       127U
#define PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX 127U

/*
Summary: the symbols Proteus looks up in a plugin image.
*/
#define PROTEUS_PLUGIN_METADATA_SYMBOL   "proteus_plugin_metadata"
#define PROTEUS_PLUGIN_DESCRIPTOR_SYMBOL "proteus_plugin_descriptor"
#define PROTEUS_PLUGIN_INTERFACES_SYMBOL "proteus_plugin_interfaces"
/*
Followed by the interface's C name.
*/
#define PROTEUS_INTERFACE_SYMBOL_PREFIX "proteus_interface_"

/*
Summary: the limits of one interface's identifier, C name and functions.
Description:
  An identifier is e.g. "app.log" and a C name e.g. AppLog.
*/
#define PROTEUS_INTERFACE_IDENTIFIER_LENGTH_MAX 127U
#define PROTEUS_INTERFACE_NAME_LENGTH_MAX       63U
#define PROTEUS_INTERFACE_FUNCTIONS_MAXIMUM     256U
/*
Summary: room for a type spelling or name in a schema, terminator included.
*/
#define PROTEUS_SCHEMA_TEXT_CAPACITY 64U
/*
Summary: most schema entries of one interface, the ending one not counted.
*/
#define PROTEUS_INTERFACE_SCHEMA_ENTRIES_MAXIMUM 4096U
/*
Summary: most required and provided interfaces of one plugin, together.
*/
#define PROTEUS_PLUGIN_INTERFACES_MAXIMUM 64U

/* ---------------------------------------------------------------------------- */
/* VERSIONS                                                                     */
/* ---------------------------------------------------------------------------- */

/*
Summary: PROTEUS_VERSION packs a plugin or interface version.
Description:
  A constant expression, and the only way versions are written.
*/
#define PROTEUS_VERSION(major, minor, patch) NEXUS_VERSION_PACK(0, major, minor, patch)

/*
Summary: most excluded versions of one constraint.
*/
#define PROTEUS_VERSION_EXCLUSIONS_MAXIMUM 8U

/*
Summary: ProteusVersionForm, how a constraint compares a version.
*/
typedef enum ProteusVersionForm {
  PVF_COMPATIBLE = 1, /* at least minimum, with the same major version */
  PVF_EXACT,          /* minimum only */
  PVF_MINIMUM,        /* at least minimum */
  PVF_RANGE           /* from minimum to maximum, both included */
} ProteusVersionForm;

/*
Summary: ProteusVersionConstraint, which versions are acceptable.
Description:
  Plain data without pointers.
Fields:
  form            a ProteusVersionForm; zero is not a form
  excluded_count  used entries of excluded, at most PROTEUS_VERSION_EXCLUSIONS_MAXIMUM
  minimum         the version the form compares with
  maximum         PVF_RANGE only
  excluded        versions refused even when the form accepts them
The macros below are braced constants. The ones ending in _EXCLUDING count the
versions they are given.
*/
typedef struct ProteusVersionConstraint {
  uint32 form;
  uint32 excluded_count;

  NexusSemanticVersion minimum;
  NexusSemanticVersion maximum;
  NexusSemanticVersion excluded[PROTEUS_VERSION_EXCLUSIONS_MAXIMUM];
} ProteusVersionConstraint;

/*
Summary: braced constants for the four forms, without exclusions.
*/
#define PROTEUS_VERSION_COMPATIBLE(version) {PVF_COMPATIBLE, 0U, (version), 0U, {0U}}
#define PROTEUS_VERSION_EXACT(version)      {PVF_EXACT, 0U, (version), 0U, {0U}}
#define PROTEUS_VERSION_MINIMUM(version)    {PVF_MINIMUM, 0U, (version), 0U, {0U}}
#define PROTEUS_VERSION_RANGE(low, high)    {PVF_RANGE, 0U, (low), (high), {0U}}

/*
Summary: braced constants of three forms with 1 to 8 excluded versions.
Description:
  Exact has no such form: excluding from one version leaves nothing or changes
  nothing.

    ProteusVersionConstraint constraint =
        PROTEUS_VERSION_MINIMUM_EXCLUDING(PROTEUS_VERSION(1, 0, 0), PROTEUS_VERSION(1, 2, 0));
*/
#define PROTEUS_VERSION_COMPATIBLE_EXCLUDING(version, ...)                                                                                           \
  {                                                                                                                                                  \
    PVF_COMPATIBLE, PROTEUS_EXCLUDED_COUNT_(__VA_ARGS__), (version), 0U, {                                                                           \
      __VA_ARGS__                                                                                                                                    \
    }                                                                                                                                                \
  }
#define PROTEUS_VERSION_MINIMUM_EXCLUDING(version, ...)                                                                                              \
  {                                                                                                                                                  \
    PVF_MINIMUM, PROTEUS_EXCLUDED_COUNT_(__VA_ARGS__), (version), 0U, {                                                                              \
      __VA_ARGS__                                                                                                                                    \
    }                                                                                                                                                \
  }
#define PROTEUS_VERSION_RANGE_EXCLUDING(low, high, ...)                                                                                              \
  {                                                                                                                                                  \
    PVF_RANGE, PROTEUS_EXCLUDED_COUNT_(__VA_ARGS__), (low), (high), {                                                                                \
      __VA_ARGS__                                                                                                                                    \
    }                                                                                                                                                \
  }

/*
Internal to the three above: how many versions, up to the most there may be.
*/
#define PROTEUS_EXCLUDED_COUNT_(...)                                                                                                                 \
  PROTEUS_SELECT_(__VA_ARGS__, TOO_MANY_, TOO_MANY_, TOO_MANY_, TOO_MANY_, TOO_MANY_, TOO_MANY_, TOO_MANY_, TOO_MANY_, TOO_MANY_, 8U, 7U, 6U, 5U,    \
                  4U, 3U, 2U, 1U, 0U)

/* ---------------------------------------------------------------------------- */
/* STATIC METADATA                                                              */
/* ---------------------------------------------------------------------------- */

/*
Summary: ProteusPluginMetadata, a plugin's identity.
Description:
  It is read from the image before the image is loaded.
Description: written by PROTEUS_PLUGIN_DEFINE and covered by the signature.
*/
typedef struct ProteusPluginMetadata {
  uint32 metadata_version;
  uint32 metadata_size;

  NexusSemanticVersion proteus_abi_version;
  NexusSemanticVersion plugin_version;

  char plugin_name[PROTEUS_PLUGIN_NAME_LENGTH_MAX + 1U];
  char plugin_identifier[PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U];
} ProteusPluginMetadata;

/* ---------------------------------------------------------------------------- */
/* RUNTIME DESCRIPTOR                                                           */
/* ---------------------------------------------------------------------------- */

/*
Summary: ProteusState, the state a plugin carries across a replacement.
Ownership:
  data stays owned by the plugin that returned
  it and must stay valid until that plugin is unloaded or resumed. The
  successor's load is given a copy, valid during that call.
Description:
  version is the plugin's own: a load that does not know it returns an error,
  and the old plugin resumes. data may be NULL only when size is 0.
*/
typedef struct ProteusState {
  const byte *data;
  uint_large  size;
  uint32      version;
} ProteusState;

/*
Summary: ProteusPluginLoadFn and its siblings, a plugin's lifecycle callbacks.
Description:
  Every callback returns NEXUS_PROGRAM_ERROR_SUCCESS() or a Nexus error;
  returning NULL counts as a failure. load gets a NULL state on a first load, and
  when the plugin it replaces has no suspend. suspend releases what the successor needs
  to claim; returning an error means the plugin is still running. resume takes
  it back. unload must accept a suspended instance.
Ownership:
  user_data is the plugin's own; Proteus only passes it back.
Thread-safety: called on the thread that called the loader operation.
*/
typedef NexusError *ProteusPluginLoadFn(const ProteusState *state, void **out_user_data);
typedef NexusError *ProteusPluginUnloadFn(void *user_data);
typedef NexusError *ProteusPluginSuspendFn(void *user_data, ProteusState *out_state);
typedef NexusError *ProteusPluginResumeFn(void *user_data);

/*
Summary: ProteusPluginLifecycle, a plugin's callbacks. load and unload may be
  NULL; suspend and resume are both set or both NULL.
Description:
  Without load a plugin loads successfully and its user_data is NULL. Without
  unload nothing is called before the image is unloaded. A plugin without load
  cannot take over state: replacing a plugin that suspends with a state size
  above zero by one is refused, and the old plugin resumes.
*/
typedef struct ProteusPluginLifecycle {
  ProteusPluginLoadFn    *load;
  ProteusPluginUnloadFn  *unload;
  ProteusPluginSuspendFn *suspend;
  ProteusPluginResumeFn  *resume;
} ProteusPluginLifecycle;

/*
Summary: what Proteus reads once the image is loaded.
Description:
  Written by PROTEUS_PLUGIN_DEFINE.
*/
typedef struct ProteusPluginDescriptor {
  const ProteusPluginLifecycle *lifecycle;

  /* The import and export variables, in the order of the interface records. */
  void *const *tables;
  uint_large   table_count;
} ProteusPluginDescriptor;

/* ---------------------------------------------------------------------------- */
/* PLUGIN FAILURE                                                               */
/* ---------------------------------------------------------------------------- */

#define PROTEUS_ERROR_LIBRARY_IDENTIFIER NEXUS_PROGRAM_ERROR_LIBRARY_IDENTIFIER_CREATE('P', 'R', 'T', 'S')

#define PROTEUS_PLUGIN_ERROR_LIST(X, library, facility) X(PROTEUS_PLUGIN_REPORTED_FAILURE, 0U, 1U, library, facility)

NEXUS_ERROR_FACILITY_DEFINE(ProteusPluginError, PROTEUS_ERROR_LIBRARY_IDENTIFIER, NEXUS_PROGRAM_ERROR_FACILITY_IDENTIFIER_CREATE('P', 'L', 'G', 'N'),
                            PROTEUS_PLUGIN_ERROR_LIST)

/*
Summary: PROTEUS_PLUGIN_FAILURE, a callback's failure with a message.
Description:
  The host logs the message and reports a code of its own, so a plugin needs no
  error codes. NULL also counts as a failure and says nothing. It links the
  plugin against Nexus, as NEXUS_PROGRAM_ERROR_SUCCESS does.

    return PROTEUS_PLUGIN_FAILURE("unknown state version");

Ownership: message is read during the call. The error is Nexus's.
*/
#define PROTEUS_PLUGIN_FAILURE(message) NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_PLUGIN_REPORTED_FAILURE, "%s", (message))

/* ---------------------------------------------------------------------------- */
/* SYMBOL EXPORT                                                                */
/* ---------------------------------------------------------------------------- */

/*
Summary: how PROTEUS_PLUGIN_DEFINE exports the symbols Proteus looks up.
*/
#ifdef __cplusplus
#  define PROTEUS_PLUGIN_LINKAGE extern "C"
#else
#  define PROTEUS_PLUGIN_LINKAGE
#endif

#if NEXUS_PLATFORM_WINDOWS
#  define PROTEUS_PLUGIN_EXPORT PROTEUS_PLUGIN_LINKAGE __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#  define PROTEUS_PLUGIN_EXPORT PROTEUS_PLUGIN_LINKAGE __attribute__((visibility("default")))
#else
#  error Unsupported plugin export mechanism.
#endif

#define PROTEUS_PLUGIN_HIDDEN __attribute__((visibility("hidden")))

/* ---------------------------------------------------------------------------- */
/* INTERFACES                                                                   */
/* ---------------------------------------------------------------------------- */

/*
Summary: PROTEUS_INTERFACE_DEFINE writes an interface's table type and schema
  from one list of its functions.
Description:
  An interface is written once, as a list macro in a header the host publishes and
  both sides include:

    #define LOG_FUNCTIONS(F) F(void, write, int32, level, const char *, text)
    PROTEUS_INTERFACE_DEFINE(AppLog, "app.log", 1, 0, LOG_FUNCTIONS, PROTEUS_NO_TYPES)

  An entry is the return type, the function name, then up to 8 type, name pairs.
  Array and function pointer types are typedef'd first. The definition takes no
  semicolon and generates

    typedef struct AppLog {
      void *context;                                      the provider's pointer
      void (*write)(void *context, int32 level, const char *text);
    } AppLog;

  one function per entry, named after the interface and the entry,

    AppLog_write(const AppLog *table, int32 level, const char *text)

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

    #define RECT_FIELDS(M) M(Rect, float, width) M(Rect, float, height)
    #define DRAW_TYPES(STRUCT, OPAQUE) STRUCT(Rect, RECT_FIELDS) OPAQUE(Canvas)

  Name a type by what is left of its spelling without const, volatile, struct,
  union, enum and *. pedantic_mode requires every name that is not a C or Nexus
  scalar to be listed, because Proteus has only the spelling: typedefs of scalars,
  of arrays and of function pointers, and enums, are listed as opaque.

  Function schemas are compiled in unless PROTEUS_SCHEMAS is defined as 0 before
  this header is included. That leaves out the signatures only: the type list
  stays, so struct layouts are still compared. Spellings are compared without
  their whitespace.
*/

/*
Summary: PROTEUS_SCHEMAS as 0 leaves function schemas out of the build.
*/
#ifndef PROTEUS_SCHEMAS
#  define PROTEUS_SCHEMAS 1
#endif

/*
Summary: ProteusInterfaceDeclaration, the head of an interface record.
Description:
  Flat data that is read from a plugin image without loading it.
*/
typedef struct ProteusInterfaceDeclaration {
  uint32 record_size; /* bytes of the whole record, the schema entries included */
  uint32 function_count;

  NexusSemanticVersion version;

  char identifier[PROTEUS_INTERFACE_IDENTIFIER_LENGTH_MAX + 1U];
} ProteusInterfaceDeclaration;

/*
Summary: ProteusSchemaKind, what one schema entry describes.
*/
typedef enum ProteusSchemaKind {
  PSK_END = 0,   /* the last entry */
  PSK_FUNCTION,  /* name, return spelling and size; count parameters follow */
  PSK_PARAMETER, /* spelling and size */
  PSK_STRUCT,    /* name and size; count fields follow */
  PSK_FIELD,     /* name, spelling, size and offset */
  PSK_OPAQUE     /* name */
} ProteusSchemaKind;

/*
Summary: ProteusSchemaEntry, one entry of the schema that follows a declaration.
Description:
  The functions in table order,
then the listed types, then PSK_END.
  Fields a kind does not name are zero.
*/
typedef struct ProteusSchemaEntry {
  uint32 kind; /* a ProteusSchemaKind */
  uint32 count;
  uint32 size;
  uint32 offset;

  char name[PROTEUS_SCHEMA_TEXT_CAPACITY];
  char spelling[PROTEUS_SCHEMA_TEXT_CAPACITY];
} ProteusSchemaEntry;

/*
Summary: the empty type list and the empty interface list.
*/
#define PROTEUS_NO_TYPES(STRUCT, OPAQUE)
#define PROTEUS_NO_INTERFACES(X)

/*
Internal helpers of the two macros above; not for direct use.
*/
/*
Types and parameter names cannot be parenthesized in a declaration.
NOLINTBEGIN(bugprone-macro-parentheses)
*/
#define PROTEUS_SELECT_(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16, a17, selected, ...) selected
/*
The number of type, name pairs behind a function name; a lone one does not compile.
*/
#define PROTEUS_ARITY_(...)                                                                                                                          \
  PROTEUS_SELECT_(__VA_ARGS__, 8_, UNPAIRED_, 7_, UNPAIRED_, 6_, UNPAIRED_, 5_, UNPAIRED_, 4_, UNPAIRED_, 3_, UNPAIRED_, 2_, UNPAIRED_, 1_,          \
                  UNPAIRED_, 0_, UNPAIRED_)
#define PROTEUS_JOIN_(a, b)     PROTEUS_JOIN_NOW_(a, b)
#define PROTEUS_JOIN_NOW_(a, b) a##b

#define PROTEUS_MEMBER_(return_type, ...)                       PROTEUS_JOIN_(PROTEUS_MEMBER_, PROTEUS_ARITY_(__VA_ARGS__))(return_type, __VA_ARGS__)
#define PROTEUS_MEMBER_0_(r, f)                                 r (*f)(void *context);
#define PROTEUS_MEMBER_1_(r, f, t1, n1)                         r (*f)(void *context, t1 n1);
#define PROTEUS_MEMBER_2_(r, f, t1, n1, t2, n2)                 r (*f)(void *context, t1 n1, t2 n2);
#define PROTEUS_MEMBER_3_(r, f, t1, n1, t2, n2, t3, n3)         r (*f)(void *context, t1 n1, t2 n2, t3 n3);
#define PROTEUS_MEMBER_4_(r, f, t1, n1, t2, n2, t3, n3, t4, n4) r (*f)(void *context, t1 n1, t2 n2, t3 n3, t4 n4);
#define PROTEUS_MEMBER_5_(r, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5)         r (*f)(void *context, t1 n1, t2 n2, t3 n3, t4 n4, t5 n5);
#define PROTEUS_MEMBER_6_(r, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5, t6, n6) r (*f)(void *context, t1 n1, t2 n2, t3 n3, t4 n4, t5 n5, t6 n6);
#define PROTEUS_MEMBER_7_(r, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5, t6, n6, t7, n7)                                                              \
  r (*f)(void *context, t1 n1, t2 n2, t3 n3, t4 n4, t5 n5, t6 n6, t7 n7);
#define PROTEUS_MEMBER_8_(r, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5, t6, n6, t7, n7, t8, n8)                                                      \
  r (*f)(void *context, t1 n1, t2 n2, t3 n3, t4 n4, t5 n5, t6 n6, t7 n7, t8 n8);
#define PROTEUS_COUNT_(...) +1U

/*
The wrapper functions. Each needs the interface's name, which a list macro cannot
pass to its entries. So each entry is first rewritten to "return type, function,
pairs)", and two macros that call each other then read one entry at a time: each
leaves its successor's call open, holding the name, for the next entry to close.
Two are needed because a macro does not expand inside itself.
*/
#define PROTEUS_ELEMENT_(return_type, ...) return_type, __VA_ARGS__)
#define PROTEUS_WRAPPERS_(Name, ...) PROTEUS_WALK_A_(Name, __VA_ARGS__ PROTEUS_END_, ~)

/*
An entry is the end, one returning void, or one returning a value. The probe
expands only when the whole return type is the token it is named after, so
void * is a value.
*/
#define PROTEUS_PROBE_void()         ~, VOID_ /* NOLINT(readability-identifier-naming): named after the token it matches */
#define PROTEUS_PROBE_PROTEUS_END_() ~, END_
#define PROTEUS_SECOND_(a, b, ...)   b
#define PROTEUS_KIND_PICK_(...)      PROTEUS_SECOND_(__VA_ARGS__, VALUE_, ~)
#define PROTEUS_KIND_(return_type)   PROTEUS_KIND_PICK_(PROTEUS_PROBE_##return_type())

#define PROTEUS_WALK_A_(Name, return_type, ...) PROTEUS_JOIN_(PROTEUS_WALK_A_, PROTEUS_KIND_(return_type))(Name, return_type, __VA_ARGS__)
#define PROTEUS_WALK_B_(Name, return_type, ...) PROTEUS_JOIN_(PROTEUS_WALK_B_, PROTEUS_KIND_(return_type))(Name, return_type, __VA_ARGS__)
#define PROTEUS_WALK_A_END_(Name, return_type, ...)
#define PROTEUS_WALK_B_END_(Name, return_type, ...)
#define PROTEUS_WALK_A_VOID_(Name, return_type, ...)  PROTEUS_WRAPPER_(Name, return_type, PROTEUS_CALL_, __VA_ARGS__) PROTEUS_WALK_B_(Name,
#define PROTEUS_WALK_B_VOID_(Name, return_type, ...)  PROTEUS_WRAPPER_(Name, return_type, PROTEUS_CALL_, __VA_ARGS__) PROTEUS_WALK_A_(Name,
#define PROTEUS_WALK_A_VALUE_(Name, return_type, ...) PROTEUS_WRAPPER_(Name, return_type, PROTEUS_RETURN_, __VA_ARGS__) PROTEUS_WALK_B_(Name,
#define PROTEUS_WALK_B_VALUE_(Name, return_type, ...) PROTEUS_WRAPPER_(Name, return_type, PROTEUS_RETURN_, __VA_ARGS__) PROTEUS_WALK_A_(Name,

/*
One wrapper. statement is PROTEUS_CALL_ or PROTEUS_RETURN_, and the varargs are
the function name and its pairs. The head leaves its parameter list open.
*/
#define PROTEUS_CALL_(call)   call
#define PROTEUS_RETURN_(call) return call
#define PROTEUS_WRAPPER_(Name, return_type, statement, ...)                                                                                          \
  PROTEUS_JOIN_(PROTEUS_WRAPPER_, PROTEUS_ARITY_(__VA_ARGS__))(Name, return_type, statement, __VA_ARGS__)
#define PROTEUS_WRAPPER_HEAD_(Name, return_type, f) static NEXUS_MAYBE_UNUSED return_type Name##_##f(const Name *proteus_table
#define PROTEUS_WRAPPER_0_(N, r, statement, f)                                                                                                       \
  PROTEUS_WRAPPER_HEAD_(N, r, f)) {                                                                                                                  \
    statement(proteus_table->f(proteus_table->context));                                                                                             \
  }
#define PROTEUS_WRAPPER_1_(N, r, statement, f, t1, n1)                                                                                               \
  PROTEUS_WRAPPER_HEAD_(N, r, f), t1 n1) {                                                                                                           \
    statement(proteus_table->f(proteus_table->context, n1));                                                                                         \
  }
#define PROTEUS_WRAPPER_2_(N, r, statement, f, t1, n1, t2, n2)                                                                                       \
  PROTEUS_WRAPPER_HEAD_(N, r, f), t1 n1, t2 n2) {                                                                                                    \
    statement(proteus_table->f(proteus_table->context, n1, n2));                                                                                     \
  }
#define PROTEUS_WRAPPER_3_(N, r, statement, f, t1, n1, t2, n2, t3, n3)                                                                               \
  PROTEUS_WRAPPER_HEAD_(N, r, f), t1 n1, t2 n2, t3 n3) {                                                                                             \
    statement(proteus_table->f(proteus_table->context, n1, n2, n3));                                                                                 \
  }
#define PROTEUS_WRAPPER_4_(N, r, statement, f, t1, n1, t2, n2, t3, n3, t4, n4)                                                                       \
  PROTEUS_WRAPPER_HEAD_(N, r, f), t1 n1, t2 n2, t3 n3, t4 n4) {                                                                                      \
    statement(proteus_table->f(proteus_table->context, n1, n2, n3, n4));                                                                             \
  }
#define PROTEUS_WRAPPER_5_(N, r, statement, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5)                                                               \
  PROTEUS_WRAPPER_HEAD_(N, r, f), t1 n1, t2 n2, t3 n3, t4 n4, t5 n5) {                                                                               \
    statement(proteus_table->f(proteus_table->context, n1, n2, n3, n4, n5));                                                                         \
  }
#define PROTEUS_WRAPPER_6_(N, r, statement, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5, t6, n6)                                                       \
  PROTEUS_WRAPPER_HEAD_(N, r, f), t1 n1, t2 n2, t3 n3, t4 n4, t5 n5, t6 n6) {                                                                        \
    statement(proteus_table->f(proteus_table->context, n1, n2, n3, n4, n5, n6));                                                                     \
  }
#define PROTEUS_WRAPPER_7_(N, r, statement, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5, t6, n6, t7, n7)                                               \
  PROTEUS_WRAPPER_HEAD_(N, r, f), t1 n1, t2 n2, t3 n3, t4 n4, t5 n5, t6 n6, t7 n7) {                                                                 \
    statement(proteus_table->f(proteus_table->context, n1, n2, n3, n4, n5, n6, n7));                                                                 \
  }
#define PROTEUS_WRAPPER_8_(N, r, statement, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5, t6, n6, t7, n7, t8, n8)                                       \
  PROTEUS_WRAPPER_HEAD_(N, r, f), t1 n1, t2 n2, t3 n3, t4 n4, t5 n5, t6 n6, t7 n7, t8 n8) {                                                          \
    statement(proteus_table->f(proteus_table->context, n1, n2, n3, n4, n5, n6, n7, n8));                                                             \
  }

/*
A constant that does not compile when the text does not fit its entry.
*/
#define PROTEUS_TEXT_CHECK_(text) (0U * (uint32)NEXUS_SIZEOF(char[(NEXUS_SIZEOF(text) <= PROTEUS_SCHEMA_TEXT_CAPACITY) ? 1 : -1]))
#define PROTEUS_TYPE_SIZE_(type)  ((uint32)NEXUS_SIZEOF(type))

/*
sizeof(void) is not C, so a void return has its own size, zero.
*/
#ifdef __cplusplus
template<class T> struct ProteusReturnSize_ {
  static const uint32 value = (uint32)sizeof(T);
};
template<> struct ProteusReturnSize_<void> {
  static const uint32 value = 0U;
};
#  define PROTEUS_RETURN_SIZE_(type) (ProteusReturnSize_<type>::value)
#else
#  define PROTEUS_RETURN_SIZE_(type)                                                                                                                 \
    (__builtin_types_compatible_p(type, void)                                                                                                        \
         ? 0U                                                                                                                                        \
         : (uint32)NEXUS_SIZEOF(*__builtin_choose_expr(__builtin_types_compatible_p(type, void), (char *)0, (type *)0)))
#endif

/*
The entries of one function: itself and one per parameter.
*/
#define PROTEUS_ENTRIES_(return_type, ...) PROTEUS_JOIN_(PROTEUS_ENTRIES_, PROTEUS_ARITY_(__VA_ARGS__))
#define PROTEUS_ENTRIES_0_                 +1U
#define PROTEUS_ENTRIES_1_                 +2U
#define PROTEUS_ENTRIES_2_                 +3U
#define PROTEUS_ENTRIES_3_                 +4U
#define PROTEUS_ENTRIES_4_                 +5U
#define PROTEUS_ENTRIES_5_                 +6U
#define PROTEUS_ENTRIES_6_                 +7U
#define PROTEUS_ENTRIES_7_                 +8U
#define PROTEUS_ENTRIES_8_                 +9U

#define PROTEUS_FUNCTION_(return_type, ...) PROTEUS_JOIN_(PROTEUS_FUNCTION_, PROTEUS_ARITY_(__VA_ARGS__))(return_type, __VA_ARGS__)
#define PROTEUS_HEAD_(r, f, parameters)                                                                                                              \
  {PSK_FUNCTION, (parameters), PROTEUS_RETURN_SIZE_(r) + PROTEUS_TEXT_CHECK_(#r) + PROTEUS_TEXT_CHECK_(#f), 0U, #f, #r},
#define PROTEUS_PARAMETER_(t)                             {PSK_PARAMETER, 0U, PROTEUS_TYPE_SIZE_(t) + PROTEUS_TEXT_CHECK_(#t), 0U, "", #t},
#define PROTEUS_FUNCTION_0_(r, f)                         PROTEUS_HEAD_(r, f, 0U)
#define PROTEUS_FUNCTION_1_(r, f, t1, n1)                 PROTEUS_HEAD_(r, f, 1U) PROTEUS_PARAMETER_(t1)
#define PROTEUS_FUNCTION_2_(r, f, t1, n1, t2, n2)         PROTEUS_HEAD_(r, f, 2U) PROTEUS_PARAMETER_(t1) PROTEUS_PARAMETER_(t2)
#define PROTEUS_FUNCTION_3_(r, f, t1, n1, t2, n2, t3, n3) PROTEUS_HEAD_(r, f, 3U) PROTEUS_PARAMETER_(t1) PROTEUS_PARAMETER_(t2) PROTEUS_PARAMETER_(t3)
#define PROTEUS_FUNCTION_4_(r, f, t1, n1, t2, n2, t3, n3, t4, n4)                                                                                    \
  PROTEUS_HEAD_(r, f, 4U) PROTEUS_PARAMETER_(t1) PROTEUS_PARAMETER_(t2) PROTEUS_PARAMETER_(t3) PROTEUS_PARAMETER_(t4)
#define PROTEUS_FUNCTION_5_(r, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5)                                                                            \
  PROTEUS_HEAD_(r, f, 5U)                                                                                                                            \
  PROTEUS_PARAMETER_(t1) PROTEUS_PARAMETER_(t2) PROTEUS_PARAMETER_(t3) PROTEUS_PARAMETER_(t4) PROTEUS_PARAMETER_(t5)
#define PROTEUS_FUNCTION_6_(r, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5, t6, n6)                                                                    \
  PROTEUS_HEAD_(r, f, 6U)                                                                                                                            \
  PROTEUS_PARAMETER_(t1) PROTEUS_PARAMETER_(t2) PROTEUS_PARAMETER_(t3) PROTEUS_PARAMETER_(t4) PROTEUS_PARAMETER_(t5) PROTEUS_PARAMETER_(t6)
#define PROTEUS_FUNCTION_7_(r, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5, t6, n6, t7, n7)                                                            \
  PROTEUS_HEAD_(r, f, 7U)                                                                                                                            \
  PROTEUS_PARAMETER_(t1)                                                                                                                             \
  PROTEUS_PARAMETER_(t2) PROTEUS_PARAMETER_(t3) PROTEUS_PARAMETER_(t4) PROTEUS_PARAMETER_(t5) PROTEUS_PARAMETER_(t6) PROTEUS_PARAMETER_(t7)
#define PROTEUS_FUNCTION_8_(r, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5, t6, n6, t7, n7, t8, n8)                                                    \
  PROTEUS_HEAD_(r, f, 8U)                                                                                                                            \
  PROTEUS_PARAMETER_(t1)                                                                                                                             \
  PROTEUS_PARAMETER_(t2)                                                                                                                             \
  PROTEUS_PARAMETER_(t3) PROTEUS_PARAMETER_(t4) PROTEUS_PARAMETER_(t5) PROTEUS_PARAMETER_(t6) PROTEUS_PARAMETER_(t7) PROTEUS_PARAMETER_(t8)

#define PROTEUS_STRUCT_ENTRIES_(Type, FIELDS) +1U FIELDS(PROTEUS_COUNT_)
#define PROTEUS_OPAQUE_ENTRIES_(Type)         +1U
#define PROTEUS_STRUCT_(Type, FIELDS)                                                                                                                \
  {PSK_STRUCT, 0U FIELDS(PROTEUS_COUNT_), PROTEUS_TYPE_SIZE_(Type) + PROTEUS_TEXT_CHECK_(#Type), 0U, #Type, ""}, FIELDS(PROTEUS_FIELD_)
/*
The spelled type of a field must be as large as the field.
*/
#define PROTEUS_FIELD_(Type, field_type, field)                                                                                                      \
  {PSK_FIELD,                                                                                                                                        \
   0U,                                                                                                                                               \
   PROTEUS_TYPE_SIZE_(field_type) + PROTEUS_TEXT_CHECK_(#field_type) + PROTEUS_TEXT_CHECK_(#field) +                                                 \
       (0U * (uint32)NEXUS_SIZEOF(char[(NEXUS_SIZEOF(field_type) == NEXUS_SIZEOF(((Type *)0)->field)) ? 1 : -1])),                                   \
   (uint32)NEXUS_OFFSETOF(Type, field),                                                                                                              \
   #field,                                                                                                                                           \
   #field_type},
#define PROTEUS_OPAQUE_(Type) {PSK_OPAQUE, 0U, PROTEUS_TEXT_CHECK_(#Type), 0U, #Type, ""},

/*
The record is weak, so every translation unit may define it, and exported, so
Proteus finds it by name in the image.
*/
#define PROTEUS_RECORD_LINKAGE_ PROTEUS_PLUGIN_LINKAGE __attribute__((weak, visibility("default"), used))
#define PROTEUS_DECLARATION_(Name, identifier_, major, minor, FUNCTIONS)                                                                             \
  {(uint32)NEXUS_SIZEOF(proteus_interface_##Name), 0U FUNCTIONS(PROTEUS_COUNT_), PROTEUS_VERSION(major, minor, 0), identifier_}

/*
The function part of a schema, which PROTEUS_SCHEMAS as 0 leaves out.
*/
#if PROTEUS_SCHEMAS
#  define PROTEUS_FUNCTION_ENTRY_COUNT_(FUNCTIONS) FUNCTIONS(PROTEUS_ENTRIES_)
#  define PROTEUS_FUNCTION_ENTRIES_(FUNCTIONS)     FUNCTIONS(PROTEUS_FUNCTION_)
#else
#  define PROTEUS_FUNCTION_ENTRY_COUNT_(FUNCTIONS)
#  define PROTEUS_FUNCTION_ENTRIES_(FUNCTIONS)
#endif

#define PROTEUS_SCHEMA_COUNT_(FUNCTIONS, TYPES) (0U PROTEUS_FUNCTION_ENTRY_COUNT_(FUNCTIONS) TYPES(PROTEUS_STRUCT_ENTRIES_, PROTEUS_OPAQUE_ENTRIES_))

#define PROTEUS_RECORD_(Name, identifier_, major, minor, FUNCTIONS, TYPES)                                                                           \
  typedef char Name##SchemaSizeCheck[(PROTEUS_SCHEMA_COUNT_(FUNCTIONS, TYPES) <= PROTEUS_INTERFACE_SCHEMA_ENTRIES_MAXIMUM) ? 1 : -1];                \
  typedef struct Name##InterfaceRecord {                                                                                                             \
    ProteusInterfaceDeclaration declaration;                                                                                                         \
    ProteusSchemaEntry          schema[1U + PROTEUS_SCHEMA_COUNT_(FUNCTIONS, TYPES)];                                                                \
  } Name##InterfaceRecord;                                                                                                                           \
  PROTEUS_RECORD_LINKAGE_                                                                                                                            \
  const Name##InterfaceRecord proteus_interface_##Name = /* NOLINT(misc-use-internal-linkage) */                                                     \
      {PROTEUS_DECLARATION_(Name, identifier_, major, minor, FUNCTIONS),                                                                             \
       {PROTEUS_FUNCTION_ENTRIES_(FUNCTIONS) TYPES(PROTEUS_STRUCT_, PROTEUS_OPAQUE_){PSK_END, 0U, 0U, 0U, "", ""}}};

#define PROTEUS_INTERFACE_DEFINE(Name, identifier_, major, minor, FUNCTIONS, TYPES)                                                                  \
  typedef struct Name {                                                                                                                              \
    void *context;                                                                                                                                   \
    FUNCTIONS(PROTEUS_MEMBER_)                                                                                                                       \
  } Name;                                                                                                                                            \
  typedef char Name##IdentifierLengthCheck[(NEXUS_SIZEOF("" identifier_) <= PROTEUS_INTERFACE_IDENTIFIER_LENGTH_MAX + 1U) ? 1 : -1];                 \
  typedef char Name##NameLengthCheck[(NEXUS_SIZEOF(#Name) <= PROTEUS_INTERFACE_NAME_LENGTH_MAX + 1U) ? 1 : -1];                                      \
  typedef char Name##FunctionCountCheck[((0U FUNCTIONS(PROTEUS_COUNT_)) <= PROTEUS_INTERFACE_FUNCTIONS_MAXIMUM) ? 1 : -1];                           \
  typedef char Name##LayoutCheck[(NEXUS_SIZEOF(Name) == (1U FUNCTIONS(PROTEUS_COUNT_)) * NEXUS_SIZEOF(void *)) ? 1 : -1];                            \
  PROTEUS_WRAPPERS_(Name, FUNCTIONS(PROTEUS_ELEMENT_))                                                                                               \
  PROTEUS_RECORD_(Name, identifier_, major, minor, FUNCTIONS, TYPES)
/* NOLINTEND(bugprone-macro-parentheses) */

/* ---------------------------------------------------------------------------- */
/* PLUGIN IMPORTS AND EXPORTS                                                   */
/* ---------------------------------------------------------------------------- */

/*
Summary: whether a required interface may be absent.
*/
#define PROTEUS_REQUIRED 1U
#define PROTEUS_OPTIONAL 0U

/*
Summary: PROTEUS_IMPORT_DEFINE and PROTEUS_EXPORT_DEFINE, a plugin's tables.
Description:
  They define the variables of a plugin's required and provided interfaces.
  A plugin lists its interfaces:

    #define REQUIRES(R) R(AppLog, PROTEUS_REQUIRED, PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0)))
    #define PROVIDES(P) P(Greeter)

  For each required interface it defines the variable AppLog_import, which Proteus
  fills before load. Functions the host does not have are NULL, and everything is
  NULL for an absent optional interface. Call them as
  AppLog_write(&AppLog_import, 1, "x").

    PROTEUS_IMPORT_DEFINE(AppLog);

  For each provided interface it defines the variable Greeter_export, whose
  context it may set until the host binds it.

    PROTEUS_EXPORT_DEFINE(Greeter) = {NULL, greet};
*/
/*
Not static: other translation units of the plugin may use them.
*/
#define PROTEUS_IMPORT_DEFINE(Name) PROTEUS_PLUGIN_HIDDEN Name Name##_import /* NOLINT(misc-use-internal-linkage,bugprone-macro-parentheses) */
#define PROTEUS_EXPORT_DEFINE(Name) PROTEUS_PLUGIN_HIDDEN Name Name##_export /* NOLINT(misc-use-internal-linkage,bugprone-macro-parentheses) */

/*
Summary: the direction of one interface of a plugin.
*/
#define PROTEUS_INTERFACE_REQUIRES 1U
#define PROTEUS_INTERFACE_PROVIDES 2U

/*
Summary: ProteusPluginInterfaceUse, one interface a plugin requires or provides.
Description:
  A zeroed record ends the list.
*/
typedef struct ProteusPluginInterfaceUse {
  uint32 direction; /* PROTEUS_INTERFACE_REQUIRES or PROTEUS_INTERFACE_PROVIDES */
  uint32 presence;  /* PROTEUS_REQUIRED or PROTEUS_OPTIONAL; requires only */

  ProteusVersionConstraint constraint; /* requires only */

  char name[PROTEUS_INTERFACE_NAME_LENGTH_MAX + 1U]; /* names the interface record */
} ProteusPluginInterfaceUse;

/*
Internal helpers of PROTEUS_PLUGIN_DEFINE; not for direct use.
*/
/*
NOLINTBEGIN(bugprone-macro-parentheses): these expand to list elements.
*/
#define PROTEUS_REQUIRES_RECORD_(Name, presence, ...) {PROTEUS_INTERFACE_REQUIRES, (presence), __VA_ARGS__, #Name},
#define PROTEUS_PROVIDES_RECORD_(Name)                {PROTEUS_INTERFACE_PROVIDES, 0U, {0U, 0U, 0U, 0U, {0U}}, #Name},
#define PROTEUS_REQUIRES_TABLE_(Name, presence, ...)  &Name##_import,
#define PROTEUS_PROVIDES_TABLE_(Name)                 &Name##_export,
/* NOLINTEND(bugprone-macro-parentheses) */

/* ---------------------------------------------------------------------------- */
/* PLUGIN DECLARATION                                                           */
/* ---------------------------------------------------------------------------- */

/*
Summary: the signature record's symbol, format and algorithm.
*/
#define PROTEUS_PLUGIN_SIGNATURE_SYMBOL     "proteus_plugin_signature"
#define PROTEUS_SIGNATURE_FORMAT_VERSION    1U
#define PROTEUS_SIGNATURE_ALGORITHM_ED25519 1U

/*
Summary: ProteusPluginSignature, the record proteus_sign fills in a built plugin.
Description:
  The signature covers the whole file with the signature bytes themselves taken
  as zero. Zero key and signature mean unsigned.
*/
typedef struct ProteusPluginSignature {
  uint32 format_version;
  uint32 structure_size;
  uint32 algorithm;
  byte   public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];
  byte   signature[NEXUS_SIGNATURE_ED25519_SIZE];
} ProteusPluginSignature;

typedef char ProteusPluginSignatureSizeCheck[(NEXUS_SIZEOF(ProteusPluginSignature) == 108U) ? 1 : -1];

/*
Summary: an empty signature record; used by PROTEUS_PLUGIN_DEFINE.
*/
#define PROTEUS_PLUGIN_SIGNATURE_DEFINE()                                                                                                            \
  PROTEUS_PLUGIN_EXPORT const ProteusPluginSignature proteus_plugin_signature = /* NOLINT(misc-use-internal-linkage) */ {                            \
      PROTEUS_SIGNATURE_FORMAT_VERSION, (uint32)NEXUS_SIZEOF(ProteusPluginSignature), PROTEUS_SIGNATURE_ALGORITHM_ED25519, {0}, {0}}

/*
Internal to PROTEUS_PLUGIN_DEFINE: the identity record and the signature.
*/
#define PROTEUS_PLUGIN_METADATA_DEFINE(name, identifier, version)                                                                                    \
  typedef char ProteusPluginNameLengthCheck[(NEXUS_SIZEOF("" name) <= PROTEUS_PLUGIN_NAME_LENGTH_MAX + 1U) ? 1 : -1];                                \
  typedef char ProteusPluginIdentifierLengthCheck[(NEXUS_SIZEOF("" identifier) <= PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U) ? 1 : -1];              \
  PROTEUS_PLUGIN_EXPORT const ProteusPluginMetadata proteus_plugin_metadata = /* NOLINT(misc-use-internal-linkage) */                                \
      {PROTEUS_METADATA_VERSION, (uint32)NEXUS_SIZEOF(ProteusPluginMetadata), PROTEUS_ABI_VERSION, (version), name, identifier};                     \
  PROTEUS_PLUGIN_SIGNATURE_DEFINE()

/*
Summary: define a plugin's identity, interfaces and lifecycle, once per plugin.
Params:
  name, identifier  string literals
  version           PROTEUS_VERSION(major, minor, patch)
  REQUIRES          list macro of R(Name, presence, version constraint), or
    PROTEUS_NO_INTERFACES
  PROVIDES          list macro of P(Name), or PROTEUS_NO_INTERFACES
  lifecycle         a ProteusPluginLifecycle variable
*/
#define PROTEUS_PLUGIN_DEFINE(name, identifier, version, REQUIRES, PROVIDES, lifecycle)                                                              \
  PROTEUS_PLUGIN_METADATA_DEFINE(name, identifier, version);                                                                                         \
  PROTEUS_PLUGIN_EXPORT const ProteusPluginInterfaceUse proteus_plugin_interfaces[] = /* NOLINT(misc-use-internal-linkage) */                        \
      {REQUIRES(PROTEUS_REQUIRES_RECORD_) PROVIDES(PROTEUS_PROVIDES_RECORD_){0U, 0U, {0U, 0U, 0U, 0U, {0U}}, ""}};                                   \
  static void *const proteus_plugin_tables[] = {REQUIRES(PROTEUS_REQUIRES_TABLE_) PROVIDES(PROTEUS_PROVIDES_TABLE_) NULL};                           \
  PROTEUS_PLUGIN_EXPORT const ProteusPluginDescriptor proteus_plugin_descriptor = /* NOLINT(misc-use-internal-linkage) */                            \
      {&(lifecycle), proteus_plugin_tables, (NEXUS_SIZEOF(proteus_plugin_tables) / NEXUS_SIZEOF(proteus_plugin_tables[0])) - 1U}
