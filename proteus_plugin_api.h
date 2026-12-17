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
/* STATIC METADATA                                                              */
/* ---------------------------------------------------------------------------- */

typedef struct ProteusPluginMetadata {
  uint32 metadata_version;
  uint32 metadata_size;

  NexusSemanticVersion proteus_abi_version;
  NexusSemanticVersion plugin_version;

  char plugin_name[PROTEUS_PLUGIN_NAME_LENGTH_MAX + 1U];
  char plugin_identifier[PROTEUS_PLUGIN_IDENTIFIER_LENGTH_MAX + 1U];

  byte sha256_hash_integrity[NEXUS_HASH_SHA256_SIZE];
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
      {PROTEUS_METADATA_VERSION, (uint32)NEXUS_SIZEOF(ProteusPluginMetadata), PROTEUS_ABI_VERSION, (version), name, identifier, {0}};                \
  PROTEUS_PLUGIN_SIGNATURE_DEFINE()

#define PROTEUS_PLUGIN_DESCRIPTOR_DEFINE(initialize_fn, deinitialize_fn)                                                                             \
  PROTEUS_PLUGIN_EXPORT const ProteusPluginDescriptor proteus_plugin_descriptor = {(initialize_fn), /* NOLINT(misc-use-internal-linkage) */          \
                                                                                   (deinitialize_fn)}

#define PROTEUS_PLUGIN_DEFINE(name, identifier, version, initialize_fn, deinitialize_fn)                                                             \
  PROTEUS_PLUGIN_METADATA_DEFINE(name, identifier, version);                                                                                         \
  PROTEUS_PLUGIN_DESCRIPTOR_DEFINE(initialize_fn, deinitialize_fn)
