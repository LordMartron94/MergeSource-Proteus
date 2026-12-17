#include <nexus.h>
#include <echo.h>

#include "../proteus.h"
#include "./p_internal.h"

struct PDynamicLibrary {
  ProteusRuntime *runtime;

  NexusPath plugin_path;

  byte      *mapped_data;
  uint_large mapped_data_size;

  PDynamicLibraryPlatformData *platform_data;

  boolean loaded;

  void *user_data;
};

NexusError *proteus_dynamic_library_create(ProteusRuntime *runtime, const NexusPath *path, PDynamicLibrary **out_library) {
  PDynamicLibrary *library;

  NexusError   *internal_error;
  NexusPathInfo path_info;
  boolean       path_exists;

  NexusFileHandle *library_file;

  NEXUS_PROGRAM_PRECONDITION(runtime != NULL, "runtime must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(path != NULL, "path must not be NULL");

  internal_error = nexus_filesystem_path_info_get(path, &path_info);
  if (internal_error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(internal_error);
  }

  if (path_info.type != NPT_FILE) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_PATH, "path '%s' is not a file", path->buffer);
  }

  internal_error = nexus_filesystem_path_exists(path, &path_exists, FALSE);
  if (internal_error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(internal_error);
  }

  if (!path_exists) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_PATH, "path '%s' does not exist or is a symlink", path->buffer);
  }

  library            = (PDynamicLibrary *)nexus_memory_allocate(NEXUS_SIZEOF(*library));
  library->runtime   = runtime;
  library->user_data = NULL;

  internal_error = nexus_filesystem_file_open(path, NFM_READ_BINARY, &library_file);
  if (internal_error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    nexus_memory_deallocate(library);
    return NEXUS_PROGRAM_ERRORS_FORWARD(internal_error);
  }

  internal_error = nexus_memory_map(library_file, path_info.size, NMP_READ, NMS_PRIVATE, (void **)&library->mapped_data, &library->mapped_data_size);
  if (internal_error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    nexus_filesystem_file_close(library_file); /* TODO: handle internal error. */

    nexus_memory_deallocate(library);
    return NEXUS_PROGRAM_ERRORS_FORWARD(internal_error);
  }

  internal_error = nexus_filesystem_file_close(library_file);
  if (internal_error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    nexus_memory_unmap(library->mapped_data, library->mapped_data_size); /* TODO: handle internal error. */

    nexus_memory_deallocate(library);
    return NEXUS_PROGRAM_ERRORS_FORWARD(internal_error);
  }

  internal_error =
      p_dynamic_library_platform_initialize(&library->plugin_path, library->mapped_data, library->mapped_data_size, &library->platform_data);
  if (internal_error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    nexus_memory_unmap(library->mapped_data, library->mapped_data_size);
    nexus_memory_deallocate(library);

    return NEXUS_PROGRAM_ERRORS_WRAP(internal_error, GLOBAL_PROTEUS_LIBRARY_UNRECOGNIZED_FORMAT, "path '%s' is invalid", path->buffer);
  }

  library->loaded = FALSE;

  nexus_memory_bytes_copy(path, &library->plugin_path, NEXUS_SIZEOF(NexusPath));
  echo_debug(runtime->log_context, "successfully created library for path '%s'", path->buffer);

  *out_library = library;
  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_dynamic_library_destroy(PDynamicLibrary *library) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");

  if (library->loaded == TRUE) {
    echo_warning(library->runtime->log_context, "library '%s' is still loaded, unloading now...", library->plugin_path.buffer);
    (void)proteus_dynamic_library_unload(library);
  }

  p_dynamic_library_platform_deinitialize(library->platform_data);
  nexus_memory_unmap(library->mapped_data, library->mapped_data_size); /* TODO: handle internal error. */

  nexus_memory_deallocate(library);
  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_dynamic_library_load(PDynamicLibrary *library) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");

  if (library->loaded) {
    echo_warning(library->runtime->log_context, "library '%s' is already loaded, skipping...", library->plugin_path.path_length);
    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  return p_dynamic_library_platform_load(library->platform_data);
}

NexusError *proteus_dynamic_library_unload(PDynamicLibrary *library) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");

  if (!library->loaded) {
    echo_warning(library->runtime->log_context, "library '%s' is already unloaded, skipping...", library->plugin_path.path_length);
    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  return p_dynamic_library_platform_unload(library->platform_data);
}

NexusError *proteus_dynamic_library_symbol_get(PDynamicLibrary *library, const char *symbol, void **out_data) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(symbol != NULL, "symbol must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_data != NULL, "out_data must not be NULL");

  return p_dynamic_library_platform_symbol_get(library->platform_data, symbol, out_data);
}

void proteus_dynamic_library_data_attach(PDynamicLibrary *library, void *user_data) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");

  library->user_data = user_data;
}

void *proteus_dynamic_library_data_get(const PDynamicLibrary *library) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");

  return library->user_data;
}