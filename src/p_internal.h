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

/*
Summary: walk the libraries the frozen image asks the native loader for.
Description:
  Start *cursor at 0; *out_name is NULL after the last one and borrowed until the
  library is destroyed. An image the loader could read differently is refused.
*/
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

/*
Summary: TRUE when the constraint is one p_version_constraint_check accepts.
*/
extern boolean p_version_constraint_validate(const ProteusVersionConstraint *constraint);

/*
Summary: TRUE when the version is acceptable to the constraint.
*/
extern boolean p_version_constraint_check(const ProteusVersionConstraint *constraint, NexusSemanticVersion version);

/*
The schema entries behind a declaration, the ending one not counted. They are
borrowed bytes that need not be aligned; count 0 and entries NULL is a record
without a schema. A record built with PROTEUS_SCHEMAS as 0 has the types
only.
*/
typedef struct PPluginSchema {
  const byte *entries;
  byte       *owned; /* entries, when this is a copy of its own. */
  uint_large  count;
  boolean     functions; /* The entries begin with one group per function. */
} PPluginSchema;

/*
Summary: find and validate the schema of a record.
Description:
  The record has record_size bytes and function_count functions. FALSE when the
  bytes are no schema.
*/
extern boolean p_plugin_schema_read(const void *record, uint_large record_size, uint32 function_count, PPluginSchema *out_schema);
/*
Summary: an owned copy, released with p_plugin_schema_destroy.
*/
extern PPluginSchema p_plugin_schema_copy(const PPluginSchema *schema);
extern void          p_plugin_schema_destroy(PPluginSchema *schema);
/*
Summary: TRUE when two schemas say the same of what both describe.
Description:
  Compares the first function_count functions, when both describe them, and the
  structs both list. out_name is the first of them that differs.
*/
extern boolean p_plugin_schema_match(const PPluginSchema *first, const PPluginSchema *second, uint32 function_count,
                                     char out_name[PROTEUS_SCHEMA_TEXT_CAPACITY]);

/*
Summary: TRUE when every type is a scalar or listed, for pedantic_mode.
Description:
  out_spelling is the first that is neither.
*/
extern boolean p_plugin_schema_coverage_check(const PPluginSchema *schema, char out_spelling[PROTEUS_SCHEMA_TEXT_CAPACITY]);

/*
One interface use of a plugin, with the declaration it names.
*/
typedef struct PPluginContractUse {
  ProteusInterfaceDirection direction;
  ProteusInterfacePresence  presence;

  ProteusVersionConstraint    constraint;
  ProteusInterfaceDeclaration declaration;
  PPluginSchema               schema; /* In the image of the library. */
} PPluginContractUse;

/*
Summary: TRUE when the string is not empty and ends within capacity bytes.
*/
extern boolean p_plugin_contract_string_validate(const char *string, uint_large capacity);

/*
Summary: read and validate an image's interface records without running it.
Description:
  On success the caller owns a list of PPluginContractUse in the order of the
  plugin's tables.
*/
extern NEXUS_NODISCARD NexusError *p_plugin_contract_read(PDynamicLibrary *library, NexusDataList **out_uses);
