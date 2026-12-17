#pragma once

#include <nexus.h>
#include <echo.h>

struct ProteusRuntime {
  EchoRuntime *echo;
  EchoSystem  *log_system;
  EchoContext *log_context;
};

typedef struct PDynamicLibraryPlatformData PDynamicLibraryPlatformData;

extern NexusError *p_dynamic_library_platform_initialize(const NexusPath *library_path, const byte *mapped_data, uint_large mapped_data_size,
                                                         PDynamicLibraryPlatformData **out_platform_data);
extern void        p_dynamic_library_platform_deinitialize(PDynamicLibraryPlatformData *platform_data);

extern NexusError *p_dynamic_library_platform_load(PDynamicLibraryPlatformData *platform_data);
extern NexusError *p_dynamic_library_platform_unload(PDynamicLibraryPlatformData *platform_data);

extern NexusError *p_dynamic_library_platform_symbol_get(PDynamicLibraryPlatformData *platform_data, const char *symbol, void **out_data);
extern NexusError *p_dynamic_library_platform_symbol_inspect(PDynamicLibraryPlatformData *platform_data, const char *symbol, const void **out_data,
                                                             uint_large *out_size);
