#pragma once

#include <nexus.h>
#include <echo.h>

/*
This header file is intended for plugins developed using Proteus.

For software using Proteus, use 'proteus.h' instead.
*/

#define PROTEUS_ABI_VERSION      NEXUS_VERSION_PACK(1, 0, 1, 0)
#define PROTEUS_METADATA_VERSION 1U

#define PROTEUS_PLUGIN_NAME_LENGTH_MAX       127U
#define PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX 127U

#define PROTEUS_PLUGIN_METADATA_SYMBOL   "proteus_plugin_metadata"
#define PROTEUS_PLUGIN_DESCRIPTOR_SYMBOL "proteus_plugin_descriptor"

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

typedef NexusError *ProteusPluginLoadFn(void **out_user_data);
typedef NexusError *ProteusPluginUnloadFn(void *user_data);

typedef struct ProteusPluginDescriptor {
  ProteusPluginLoadFn   *load;
  ProteusPluginUnloadFn *unload;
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
  PROTEUS_PLUGIN_EXPORT const ProteusPluginSignature proteus_plugin_signature = {                                                                    \
      PROTEUS_SIGNATURE_FORMAT_VERSION, (uint32)NEXUS_SIZEOF(ProteusPluginSignature), PROTEUS_SIGNATURE_ALGORITHM_ED25519, {0}, {0}}

/* Replace the original PROTEUS_PLUGIN_METADATA_DEFINE macro. This keeps both
   PROTEUS_PLUGIN_DEFINE and separate metadata/descriptor macro users working. */
#define PROTEUS_PLUGIN_METADATA_DEFINE(name, identifier, version)                                                                                    \
  typedef char ProteusPluginNameLengthCheck[(NEXUS_SIZEOF("" name) <= PROTEUS_PLUGIN_NAME_LENGTH_MAX + 1U) ? 1 : -1];                                \
  typedef char ProteusPluginIdentifierLengthCheck[(NEXUS_SIZEOF("" identifier) <= PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U) ? 1 : -1];              \
  PROTEUS_PLUGIN_EXPORT const ProteusPluginMetadata proteus_plugin_metadata = /* NOLINT(misc-use-internal-linkage) */                                \
      {PROTEUS_METADATA_VERSION, (uint32)NEXUS_SIZEOF(ProteusPluginMetadata), PROTEUS_ABI_VERSION, (version), name, identifier};                     \
  PROTEUS_PLUGIN_SIGNATURE_DEFINE()

#define PROTEUS_PLUGIN_DESCRIPTOR_DEFINE(initialize_fn, deinitialize_fn)                                                                             \
  PROTEUS_PLUGIN_EXPORT const ProteusPluginDescriptor proteus_plugin_descriptor = {(initialize_fn), /* NOLINT(misc-use-internal-linkage) */          \
                                                                                   (deinitialize_fn)}

#define PROTEUS_PLUGIN_DEFINE(name, identifier, version, initialize_fn, deinitialize_fn)                                                             \
  PROTEUS_PLUGIN_METADATA_DEFINE(name, identifier, version);                                                                                         \
  PROTEUS_PLUGIN_DESCRIPTOR_DEFINE(initialize_fn, deinitialize_fn)
