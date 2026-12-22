#pragma once

#include <nexus.h>
#include <echo.h>

/*
This header file is intended for plugins developed using Proteus.

For software using Proteus, use 'proteus.h' instead.
*/

#define PROTEUS_ABI_VERSION      NEXUS_VERSION_PACK(1, 0, 2, 0)
#define PROTEUS_METADATA_VERSION 1U

#define PROTEUS_PLUGIN_NAME_LENGTH_MAX       127U
#define PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX 127U

#define PROTEUS_PLUGIN_METADATA_SYMBOL   "proteus_plugin_metadata"
#define PROTEUS_PLUGIN_DESCRIPTOR_SYMBOL "proteus_plugin_descriptor"
#define PROTEUS_PLUGIN_INTERFACES_SYMBOL "proteus_plugin_interfaces"
/* Followed by the interface's C name. */
#define PROTEUS_INTERFACE_SYMBOL_PREFIX "proteus_interface_"

/* An interface identifier, e.g. "app.log", and its C name, e.g. AppLog. */
#define PROTEUS_INTERFACE_IDENTIFIER_LENGTH_MAX 127U
#define PROTEUS_INTERFACE_NAME_LENGTH_MAX       63U
#define PROTEUS_INTERFACE_FUNCTIONS_MAXIMUM     256U
/* Required and provided interfaces of one plugin, together. */
#define PROTEUS_PLUGIN_INTERFACES_MAXIMUM 64U

/* ---------------------------------------------------------------------------- */
/* VERSIONS                                                                     */
/* ---------------------------------------------------------------------------- */

/* The only way plugin and interface versions are written. A constant expression. */
#define PROTEUS_VERSION(major, minor, patch) NEXUS_VERSION_PACK(0, major, minor, patch)

#define PROTEUS_VERSION_EXCLUSIONS_MAXIMUM 8U

typedef enum ProteusVersionForm {
  PVF_COMPATIBLE = 1, /* at least minimum, with the same major version */
  PVF_EXACT,          /* minimum only */
  PVF_MINIMUM,        /* at least minimum */
  PVF_RANGE           /* from minimum to maximum, both included */
} ProteusVersionForm;

/*
Summary: which versions are acceptable. Plain data without pointers.
Fields:
  form            a ProteusVersionForm; zero is not a form
  excluded_count  used entries of excluded, at most PROTEUS_VERSION_EXCLUSIONS_MAXIMUM
  minimum         the version the form compares with
  maximum         PVF_RANGE only
  excluded        versions refused even when the form accepts them
The macros below are braced constants without exclusions. With exclusions, write
all the fields:
  {PVF_MINIMUM, 1, PROTEUS_VERSION(1, 0, 0), 0, {PROTEUS_VERSION(1, 2, 0)}}
*/
typedef struct ProteusVersionConstraint {
  uint32 form;
  uint32 excluded_count;

  NexusSemanticVersion minimum;
  NexusSemanticVersion maximum;
  NexusSemanticVersion excluded[PROTEUS_VERSION_EXCLUSIONS_MAXIMUM];
} ProteusVersionConstraint;

#define PROTEUS_VERSION_COMPATIBLE(version) {PVF_COMPATIBLE, 0U, (version), 0U, {0U}}
#define PROTEUS_VERSION_EXACT(version)      {PVF_EXACT, 0U, (version), 0U, {0U}}
#define PROTEUS_VERSION_MINIMUM(version)    {PVF_MINIMUM, 0U, (version), 0U, {0U}}
#define PROTEUS_VERSION_RANGE(low, high)    {PVF_RANGE, 0U, (low), (high), {0U}}

/* ---------------------------------------------------------------------------- */
/* STATIC METADATA                                                              */
/* ---------------------------------------------------------------------------- */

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
State carried across a replacement. data stays owned by the plugin that returned
it and must stay valid until that plugin is unloaded or resumed. The successor's
load is given a copy, valid during that call. version is the plugin's own: a load
that does not know it returns an error, and the old plugin resumes. data may be
NULL only when size is 0.
*/
typedef struct ProteusState {
  const byte *data;
  uint_large  size;
  uint32      version;
} ProteusState;

/*
Every callback returns NEXUS_PROGRAM_ERROR_SUCCESS() or a Nexus error. load gets
a NULL state on a first load, and when the plugin it replaces has no suspend.
load and unload are required; suspend and resume are both set or both NULL.
suspend releases what the successor needs to claim; returning an error means the
plugin is still running. resume takes it back. unload must accept a suspended
instance.
*/
typedef NexusError *ProteusPluginLoadFn(const ProteusState *state, void **out_user_data);
typedef NexusError *ProteusPluginUnloadFn(void *user_data);
typedef NexusError *ProteusPluginSuspendFn(void *user_data, ProteusState *out_state);
typedef NexusError *ProteusPluginResumeFn(void *user_data);

typedef struct ProteusPluginLifecycle {
  ProteusPluginLoadFn    *load;
  ProteusPluginUnloadFn  *unload;
  ProteusPluginSuspendFn *suspend;
  ProteusPluginResumeFn  *resume;
} ProteusPluginLifecycle;

/* What Proteus reads once the image is loaded. */
typedef struct ProteusPluginDescriptor {
  const ProteusPluginLifecycle *lifecycle;

  /* The import and export variables, in the order of the interface records. */
  void *const *tables;
  uint_large   table_count;
} ProteusPluginDescriptor;

/* ---------------------------------------------------------------------------- */
/* SYMBOL EXPORT                                                                */
/* ---------------------------------------------------------------------------- */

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

called as log.write(log.context, 1, "x"), and proteus_interface_AppLog, the flat
record of identifier, version and function count that Proteus compares before
any plugin code runs. A later minor version only appends functions.
*/

/* Flat data: read from a plugin image without loading it. */
typedef struct ProteusInterfaceDeclaration {
  uint32 record_size; /* bytes of the whole record */
  uint32 function_count;

  NexusSemanticVersion version;

  char identifier[PROTEUS_INTERFACE_IDENTIFIER_LENGTH_MAX + 1U];
} ProteusInterfaceDeclaration;

#define PROTEUS_NO_TYPES(T)
#define PROTEUS_NO_INTERFACES(X)

/* Internal helpers of the two macros above; not for direct use. */
/* Types and parameter names cannot be parenthesized in a declaration.
   NOLINTBEGIN(bugprone-macro-parentheses) */
#define PROTEUS_SELECT_(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16, a17, selected, ...) selected
#define PROTEUS_MEMBER_(return_type, ...)                                                                                                            \
  PROTEUS_SELECT_(__VA_ARGS__, PROTEUS_MEMBER_8_, PROTEUS_UNPAIRED_, PROTEUS_MEMBER_7_, PROTEUS_UNPAIRED_, PROTEUS_MEMBER_6_, PROTEUS_UNPAIRED_,     \
                  PROTEUS_MEMBER_5_, PROTEUS_UNPAIRED_, PROTEUS_MEMBER_4_, PROTEUS_UNPAIRED_, PROTEUS_MEMBER_3_, PROTEUS_UNPAIRED_,                  \
                  PROTEUS_MEMBER_2_, PROTEUS_UNPAIRED_, PROTEUS_MEMBER_1_, PROTEUS_UNPAIRED_, PROTEUS_MEMBER_0_, PROTEUS_UNPAIRED_)                  \
  (return_type, __VA_ARGS__)
#define PROTEUS_MEMBER_0_(r, f)                                                 r (*f)(void *context);
#define PROTEUS_MEMBER_1_(r, f, t1, n1)                                         r (*f)(void *context, t1 n1);
#define PROTEUS_MEMBER_2_(r, f, t1, n1, t2, n2)                                 r (*f)(void *context, t1 n1, t2 n2);
#define PROTEUS_MEMBER_3_(r, f, t1, n1, t2, n2, t3, n3)                         r (*f)(void *context, t1 n1, t2 n2, t3 n3);
#define PROTEUS_MEMBER_4_(r, f, t1, n1, t2, n2, t3, n3, t4, n4)                 r (*f)(void *context, t1 n1, t2 n2, t3 n3, t4 n4);
#define PROTEUS_MEMBER_5_(r, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5)         r (*f)(void *context, t1 n1, t2 n2, t3 n3, t4 n4, t5 n5);
#define PROTEUS_MEMBER_6_(r, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5, t6, n6) r (*f)(void *context, t1 n1, t2 n2, t3 n3, t4 n4, t5 n5, t6 n6);
#define PROTEUS_MEMBER_7_(r, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5, t6, n6, t7, n7)                                                              \
  r (*f)(void *context, t1 n1, t2 n2, t3 n3, t4 n4, t5 n5, t6 n6, t7 n7);
#define PROTEUS_MEMBER_8_(r, f, t1, n1, t2, n2, t3, n3, t4, n4, t5, n5, t6, n6, t7, n7, t8, n8)                                                      \
  r (*f)(void *context, t1 n1, t2 n2, t3 n3, t4 n4, t5 n5, t6 n6, t7 n7, t8 n8);
#define PROTEUS_COUNT_(...) +1U

/*
The record is weak, so every translation unit may define it, and exported, so
Proteus finds it by name in the image.
*/
#define PROTEUS_INTERFACE_DEFINE(Name, identifier_, major, minor, FUNCTIONS, TYPES)                                                                  \
  typedef struct Name {                                                                                                                              \
    void *context;                                                                                                                                   \
    FUNCTIONS(PROTEUS_MEMBER_)                                                                                                                       \
  } Name;                                                                                                                                            \
  typedef char Name##IdentifierLengthCheck[(NEXUS_SIZEOF("" identifier_) <= PROTEUS_INTERFACE_IDENTIFIER_LENGTH_MAX + 1U) ? 1 : -1];                 \
  typedef char Name##NameLengthCheck[(NEXUS_SIZEOF(#Name) <= PROTEUS_INTERFACE_NAME_LENGTH_MAX + 1U) ? 1 : -1];                                      \
  typedef char Name##FunctionCountCheck[((0U FUNCTIONS(PROTEUS_COUNT_)) <= PROTEUS_INTERFACE_FUNCTIONS_MAXIMUM) ? 1 : -1];                           \
  typedef char Name##LayoutCheck[(NEXUS_SIZEOF(Name) == (1U FUNCTIONS(PROTEUS_COUNT_)) * NEXUS_SIZEOF(void *)) ? 1 : -1];                            \
  PROTEUS_PLUGIN_LINKAGE __attribute__((weak, visibility("default"), used))                                                                          \
  const ProteusInterfaceDeclaration proteus_interface_##Name = /* NOLINT(misc-use-internal-linkage) */                                               \
      {(uint32)NEXUS_SIZEOF(ProteusInterfaceDeclaration), 0U FUNCTIONS(PROTEUS_COUNT_), PROTEUS_VERSION(major, minor, 0), identifier_};
/* NOLINTEND(bugprone-macro-parentheses) */

/* ---------------------------------------------------------------------------- */
/* PLUGIN IMPORTS AND EXPORTS                                                   */
/* ---------------------------------------------------------------------------- */

#define PROTEUS_REQUIRED 1U
#define PROTEUS_OPTIONAL 0U

/*
A plugin lists its interfaces:

  #define REQUIRES(R) R(AppLog, PROTEUS_REQUIRED, PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0)))
  #define PROVIDES(P) P(Greeter)

For each required interface it defines the variable AppLog_import, which Proteus
fills before load. Functions the host does not have are NULL, and everything is
NULL for an absent optional interface.

  PROTEUS_IMPORT_DEFINE(AppLog);

For each provided interface it defines the variable Greeter_export, whose
context it may set until the host binds it.

  PROTEUS_EXPORT_DEFINE(Greeter) = {NULL, greet};
*/
/* Not static: other translation units of the plugin may use them. */
#define PROTEUS_IMPORT_DEFINE(Name) PROTEUS_PLUGIN_HIDDEN Name Name##_import /* NOLINT(misc-use-internal-linkage,bugprone-macro-parentheses) */
#define PROTEUS_EXPORT_DEFINE(Name) PROTEUS_PLUGIN_HIDDEN Name Name##_export /* NOLINT(misc-use-internal-linkage,bugprone-macro-parentheses) */

#define PROTEUS_INTERFACE_REQUIRES 1U
#define PROTEUS_INTERFACE_PROVIDES 2U

/* One required or provided interface of a plugin. A zeroed record ends the list. */
typedef struct ProteusPluginInterfaceUse {
  uint32 direction; /* PROTEUS_INTERFACE_REQUIRES or PROTEUS_INTERFACE_PROVIDES */
  uint32 presence;  /* PROTEUS_REQUIRED or PROTEUS_OPTIONAL; requires only */

  ProteusVersionConstraint constraint; /* requires only */

  char name[PROTEUS_INTERFACE_NAME_LENGTH_MAX + 1U]; /* names the interface record */
} ProteusPluginInterfaceUse;

/* Internal helpers of PROTEUS_PLUGIN_DEFINE; not for direct use. */
/* NOLINTBEGIN(bugprone-macro-parentheses): these expand to list elements. */
#define PROTEUS_REQUIRES_RECORD_(Name, presence, ...) {PROTEUS_INTERFACE_REQUIRES, (presence), __VA_ARGS__, #Name},
#define PROTEUS_PROVIDES_RECORD_(Name)                {PROTEUS_INTERFACE_PROVIDES, 0U, {0U, 0U, 0U, 0U, {0U}}, #Name},
#define PROTEUS_REQUIRES_TABLE_(Name, presence, ...)  &Name##_import,
#define PROTEUS_PROVIDES_TABLE_(Name)                 &Name##_export,
/* NOLINTEND(bugprone-macro-parentheses) */

/* ---------------------------------------------------------------------------- */
/* PLUGIN DECLARATION                                                           */
/* ---------------------------------------------------------------------------- */

#define PROTEUS_PLUGIN_SIGNATURE_SYMBOL     "proteus_plugin_signature"
#define PROTEUS_SIGNATURE_FORMAT_VERSION    1U
#define PROTEUS_SIGNATURE_ALGORITHM_ED25519 1U

typedef struct ProteusPluginSignature {
  uint32 format_version;
  uint32 structure_size;
  uint32 algorithm;
  byte   public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];
  byte   signature[NEXUS_SIGNATURE_ED25519_SIZE];
} ProteusPluginSignature;

typedef char ProteusPluginSignatureSizeCheck[(NEXUS_SIZEOF(ProteusPluginSignature) == 108U) ? 1 : -1];

#define PROTEUS_PLUGIN_SIGNATURE_DEFINE()                                                                                                            \
  PROTEUS_PLUGIN_EXPORT const ProteusPluginSignature proteus_plugin_signature = /* NOLINT(misc-use-internal-linkage) */ {                            \
      PROTEUS_SIGNATURE_FORMAT_VERSION, (uint32)NEXUS_SIZEOF(ProteusPluginSignature), PROTEUS_SIGNATURE_ALGORITHM_ED25519, {0}, {0}}

/* Internal to PROTEUS_PLUGIN_DEFINE: the identity record and the signature. */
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
