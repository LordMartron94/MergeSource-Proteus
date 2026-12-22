#pragma once

#include <nexus.h>
#include <echo.h>

#include "../proteus.h"

struct ProteusRuntime {
  EchoRuntime *echo;
  EchoSystem  *log_system;
  EchoContext *log_context;
};

typedef struct PDynamicLibraryPlatformData PDynamicLibraryPlatformData;

extern void p_dynamic_library_mapped_data_get(const PDynamicLibrary *library, const void **out_data, uint64 *out_data_size);

/* Summary: walk the libraries the frozen image asks the native loader for.
   Start *cursor at 0; *out_name is NULL after the last one and borrowed until the
   library is destroyed. An image the loader could read differently is refused. */
extern NEXUS_NODISCARD NexusError *p_dynamic_library_dependency_next(const PDynamicLibrary *library, uint64 *cursor, const char **out_name);

extern NexusError *p_dynamic_library_platform_initialize(const NexusPath *library_path, const byte *mapped_data, uint_large mapped_data_size,
                                                         NexusFileHandle *load_snapshot, PDynamicLibraryPlatformData **out_platform_data);
extern void        p_dynamic_library_platform_deinitialize(PDynamicLibraryPlatformData *platform_data);

extern NexusError *p_dynamic_library_platform_load(PDynamicLibraryPlatformData *platform_data);
extern NexusError *p_dynamic_library_platform_unload(PDynamicLibraryPlatformData *platform_data);

extern NexusError *p_dynamic_library_platform_dependency_next(PDynamicLibraryPlatformData *platform_data, uint64 *cursor, const char **out_name);

extern NexusError *p_dynamic_library_platform_symbol_get(PDynamicLibraryPlatformData *platform_data, const char *symbol, void **out_data);
extern NexusError *p_dynamic_library_platform_symbol_inspect(PDynamicLibraryPlatformData *platform_data, const char *symbol, const void **out_data,
                                                             uint_large *out_size);

#define P_PLUGIN_SIGNATURE_DOMAIN       "PROTEUS-PLUGIN-SIGNATURE-V1"
#define P_PLUGIN_SIGNATURE_MESSAGE_SIZE (NEXUS_SIZEOF(P_PLUGIN_SIGNATURE_DOMAIN) - 1U + NEXUS_HASH_SHA256_SIZE)

extern NEXUS_NODISCARD NexusError *p_plugin_signature_record_read(const void *library_data, uint64 library_size, const void *metadata_data,
                                                                  uint_large metadata_size, const void *signature_data, uint_large signature_size,
                                                                  ProteusPluginSignature *out_record, boolean *out_present);

extern NEXUS_NODISCARD NexusError *p_plugin_signature_message_get(const void *library_data, uint64 library_size, const void *metadata_data,
                                                                  uint_large metadata_size, const void *signature_data, uint_large signature_size,
                                                                  byte out_message[P_PLUGIN_SIGNATURE_MESSAGE_SIZE]);

/* Summary: TRUE when the version is acceptable to the constraint. */
extern boolean p_version_constraint_check(const ProteusVersionConstraint *constraint, NexusSemanticVersion version);
