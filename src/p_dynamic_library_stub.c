#include <nexus.h>

#if !NEXUS_PLATFORM_LINUX
#  include "./p_internal.h"

NexusError *p_dynamic_library_platform_initialize(const NexusPath *library_path, const byte *mapped_data, uint_large mapped_data_size,
                                                  NexusFileHandle *load_snapshot, PDynamicLibraryPlatformData **out_platform_data) {
  NEXUS_PLATFORM_UNSUPPORTED_RAISE("p_dynamic_library_platform_initialize");
}

void p_dynamic_library_platform_deinitialize(PDynamicLibraryPlatformData *platform_data) {
  NEXUS_PLATFORM_UNSUPPORTED_RAISE("p_dynamic_library_platform_deinitialize");
}

NexusError *p_dynamic_library_platform_load(PDynamicLibraryPlatformData *platform_data) {
  NEXUS_PLATFORM_UNSUPPORTED_RAISE("p_dynamic_library_platform_load");
}

NexusError *p_dynamic_library_platform_unload(PDynamicLibraryPlatformData *platform_data) {
  NEXUS_PLATFORM_UNSUPPORTED_RAISE("p_dynamic_library_platform_unload");
}

NexusError *p_dynamic_library_platform_dependency_next(PDynamicLibraryPlatformData *platform_data, uint64 *cursor, const char **out_name) {
  NEXUS_PLATFORM_UNSUPPORTED_RAISE("p_dynamic_library_platform_dependency_next");
}

NexusError *p_dynamic_library_platform_symbol_get(PDynamicLibraryPlatformData *platform_data, const char *symbol, void **out_data) {
  NEXUS_PLATFORM_UNSUPPORTED_RAISE("p_dynamic_library_platform_symbol_get");
}

NexusError *p_dynamic_library_platform_symbol_inspect(PDynamicLibraryPlatformData *platform_data, const char *symbol, const void **out_data,
                                                      uint_large *out_size) {
  NEXUS_PLATFORM_UNSUPPORTED_RAISE("p_dynamic_library_platform_symbol_inspect");
}

#endif
