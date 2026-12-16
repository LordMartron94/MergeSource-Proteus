#pragma once

#include <nexus.h>
#include <echo.h>

struct ProteusRuntime {
  EchoRuntime *echo;
  EchoSystem  *log_system;
  EchoContext *log_context;
};

typedef struct PLibraryPlatformData PLibraryPlatformData;

extern NexusError *p_dynamic_library_platform_initialize(const NexusPath *library_path, const byte *mapped_data, uint_large mapped_data_size,
                                                         PLibraryPlatformData **out_platform_data);
extern void        p_dynamic_library_platform_deinitialize(PLibraryPlatformData *platform_data);

extern NexusError *p_dynamic_library_platform_load(PLibraryPlatformData *platform_data);
extern NexusError *p_dynamic_library_platform_unload(PLibraryPlatformData *platform_data);
