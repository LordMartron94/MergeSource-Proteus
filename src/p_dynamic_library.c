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

  NexusError *error;
  NexusError *cleanup_error;

  NexusPathInfo path_info;
  boolean       path_exists;

  NexusFileHandle *library_file = NULL;

  void      *mapped_data = NULL;
  uint_large file_size;

  NEXUS_PROGRAM_PRECONDITION(runtime != NULL, "runtime must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(path != NULL, "path must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_library != NULL, "out_library must not be NULL");

  *out_library = NULL;

  /* --- PATH VALIDATION --- */

  error = nexus_filesystem_path_exists(path, &path_exists, FALSE);
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  if (!path_exists) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_PATH, "path '%s' does not exist or is a symlink", path->buffer);
  }

  error = nexus_filesystem_path_info_get(path, &path_info);
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  if (path_info.type != NPT_FILE) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_PATH, "path '%s' is not a file", path->buffer);
  }

  /* --- LIBRARY ALLOCATION --- */

  library                   = (PDynamicLibrary *)nexus_memory_allocate(NEXUS_SIZEOF(*library));
  library->runtime          = runtime;
  library->plugin_path      = *path;
  library->mapped_data      = NULL;
  library->mapped_data_size = 0;
  library->platform_data    = NULL;
  library->loaded           = FALSE;
  library->user_data        = NULL;

  /* --- FILE OPENING --- */

  error = nexus_filesystem_file_open(path, NFM_READ_BINARY, &library_file);
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  error = nexus_filesystem_file_size_get(library_file, &file_size);
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  if (file_size == 0) {
    error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "library '%s' is empty", path->buffer);

    goto failure;
  }

  /* --- FILE MAPPING --- */

  error = nexus_memory_map(library_file, file_size, NMP_READ, NMS_PRIVATE, &mapped_data, &library->mapped_data_size);
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  library->mapped_data = (byte *)mapped_data;

  error        = nexus_filesystem_file_close(library_file);
  library_file = NULL;

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  /* --- PLATFORM INITIALIZATION --- */

  error = p_dynamic_library_platform_initialize(&library->plugin_path, library->mapped_data, library->mapped_data_size, &library->platform_data);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    error = NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_UNRECOGNIZED_FORMAT, "path '%s' is invalid", path->buffer);

    goto failure;
  }

  echo_debug(runtime->log_context, "successfully created library for path '%s'", path->buffer);

  *out_library = library;

  return NEXUS_PROGRAM_ERROR_SUCCESS();

failure:

  if (library_file != NULL) {
    cleanup_error = nexus_filesystem_file_close(library_file);

    if (cleanup_error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      echo_error(runtime->log_context, "failure closing library '%s' during rollback: %s", path->buffer,
                 cleanup_error->message != NULL ? cleanup_error->message : "unknown error");
    }
  }

  if (library->mapped_data != NULL) {
    cleanup_error = nexus_memory_unmap(library->mapped_data, library->mapped_data_size);

    if (cleanup_error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      NEXUS_PROGRAM_PANIC_ERROR(cleanup_error);
    }
  }

  nexus_memory_deallocate(library);

  return NEXUS_PROGRAM_ERRORS_FORWARD(error);
}

NexusError *proteus_dynamic_library_destroy(PDynamicLibrary *library) {
  NexusError *error;

  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");

  if (library->loaded) {
    echo_warning(library->runtime->log_context, "library '%s' is still loaded, unloading now...", library->plugin_path.buffer);

    error = proteus_dynamic_library_unload(library);
    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return NEXUS_PROGRAM_ERRORS_FORWARD(error);
    }
  }

  error = nexus_memory_unmap(library->mapped_data, library->mapped_data_size);
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  p_dynamic_library_platform_deinitialize(library->platform_data);

  nexus_memory_deallocate(library);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_dynamic_library_load(PDynamicLibrary *library) {
  NexusError *error;

  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");

  if (library->loaded) {
    echo_warning(library->runtime->log_context, "library '%s' is already loaded, skipping...", library->plugin_path.buffer);

    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  error = p_dynamic_library_platform_load(library->platform_data);
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  library->loaded = TRUE;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_dynamic_library_unload(PDynamicLibrary *library) {
  NexusError *error;

  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");

  if (!library->loaded) {
    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  error = p_dynamic_library_platform_unload(library->platform_data);
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  library->loaded = FALSE;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_dynamic_library_symbol_get(PDynamicLibrary *library, const char *symbol, void **out_data) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(symbol != NULL, "symbol must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_data != NULL, "out_data must not be NULL");

  return p_dynamic_library_platform_symbol_get(library->platform_data, symbol, out_data);
}

NexusError *proteus_dynamic_library_symbol_inspect(PDynamicLibrary *library, const char *symbol, const void **out_data, uint_large *out_size) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(symbol != NULL, "symbol must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_data != NULL, "out_data must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_size != NULL, "out_size must not be NULL");

  return p_dynamic_library_platform_symbol_inspect(library->platform_data, symbol, out_data, out_size);
}

void proteus_dynamic_library_data_attach(PDynamicLibrary *library, void *user_data) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");

  library->user_data = user_data;
}

void *proteus_dynamic_library_data_get(const PDynamicLibrary *library) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");

  return library->user_data;
}

void p_dynamic_library_mapped_data_get(const PDynamicLibrary *library, const void **out_data, uint64 *out_data_size) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_data != NULL, "out_data must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_data_size != NULL, "out_data_size must not be NULL");

  *out_data      = library->mapped_data;
  *out_data_size = library->mapped_data_size;
}