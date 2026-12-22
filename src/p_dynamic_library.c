#include <nexus.h>
#include <echo.h>

#include "../proteus.h"
#include "./p_internal.h"

struct PDynamicLibrary {
  ProteusRuntime *runtime;

  NexusPath plugin_path;

  NexusFileHandle *snapshot;

  byte      *mapped_data;
  uint_large mapped_data_size;

  PDynamicLibraryPlatformData *platform_data;

  boolean loaded;
  boolean unload_pending;
  boolean destroying;

  void *user_data;
};

NexusError *proteus_dynamic_library_create(ProteusRuntime *runtime, const NexusPath *path, uint_large maximum_size, boolean allow_noexec_source,
                                           PDynamicLibrary **out_library) {
  PDynamicLibrary *library;

  NexusError *error;
  NexusError *cleanup_error;

  void      *mapped_data = NULL;
  uint_large file_size;

  NEXUS_PROGRAM_PRECONDITION(runtime != NULL, "runtime must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(path != NULL, "path must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_library != NULL, "out_library must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(maximum_size > 0U, "maximum_size must be greater than 0");

  *out_library = NULL;

  /* --- LIBRARY ALLOCATION --- */

  library                   = (PDynamicLibrary *)nexus_memory_allocate(NEXUS_SIZEOF(*library));
  library->runtime          = runtime;
  library->plugin_path      = *path;
  library->snapshot         = NULL;
  library->mapped_data      = NULL;
  library->mapped_data_size = 0;
  library->platform_data    = NULL;
  library->loaded           = FALSE;
  library->unload_pending   = FALSE;
  library->destroying       = FALSE;
  library->user_data        = NULL;

  /* Freeze bytes before any ELF inspection; the original path is diagnostic
     information after capture and is never a native loading source. */

  error = nexus_filesystem_file_executable_snapshot_create(path, maximum_size, allow_noexec_source, &library->snapshot);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  error = nexus_filesystem_file_size_get(library->snapshot, &file_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  /* --- FILE MAPPING --- */

  error = nexus_memory_map(library->snapshot, file_size, NMP_READ, NMS_PRIVATE, &mapped_data, &library->mapped_data_size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto failure;
  }

  library->mapped_data = (byte *)mapped_data;

  /* --- PLATFORM INITIALIZATION --- */

  error = p_dynamic_library_platform_initialize(&library->plugin_path, library->mapped_data, file_size, library->snapshot, &library->platform_data);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    error = NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_UNRECOGNIZED_FORMAT, "path '%s' is invalid", path->buffer);

    goto failure;
  }

  echo_debug(runtime->log_context, "successfully created library for path '%s'", path->buffer);

  *out_library = library;

  return NEXUS_PROGRAM_ERROR_SUCCESS();

failure:

  if (library->snapshot != NULL) {
    cleanup_error = nexus_filesystem_file_close(library->snapshot);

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

  library->destroying = TRUE;

  if (library->loaded) {
    echo_warning(library->runtime->log_context, "library '%s' is still loaded, unloading now...", library->plugin_path.buffer);

    error = proteus_dynamic_library_unload(library);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return NEXUS_PROGRAM_ERRORS_FORWARD(error);
    }
  }

  if (library->mapped_data != NULL) {
    error = nexus_memory_unmap(library->mapped_data, library->mapped_data_size);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return NEXUS_PROGRAM_ERRORS_FORWARD(error);
    }

    library->mapped_data      = NULL;
    library->mapped_data_size = 0U;
  }

  if (library->platform_data != NULL) {
    p_dynamic_library_platform_deinitialize(library->platform_data);
    library->platform_data = NULL;
  }

  if (library->snapshot != NULL) {
    NexusFileHandle *snapshot = library->snapshot;

    /* Close consumes its handle even when it reports a delayed I/O error. */
    library->snapshot = NULL;
    error             = nexus_filesystem_file_close(snapshot);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      return NEXUS_PROGRAM_ERRORS_FORWARD(error);
    }
  }

  nexus_memory_deallocate(library);

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_dynamic_library_load(PDynamicLibrary *library) {
  NexusError *error;

  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");

  if (library->destroying || library->unload_pending || library->snapshot == NULL || library->mapped_data == NULL || library->platform_data == NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "Library cleanup has begun; retry unload or destruction only");
  }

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

  library->unload_pending = TRUE;

  error = p_dynamic_library_platform_unload(library->platform_data);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  library->loaded         = FALSE;
  library->unload_pending = FALSE;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_dynamic_library_symbol_get(PDynamicLibrary *library, const char *symbol, void **out_data) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(symbol != NULL, "symbol must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_data != NULL, "out_data must not be NULL");

  *out_data = NULL;

  if (library->destroying || library->unload_pending || library->platform_data == NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_SYMBOL_FAILURE, "Library cleanup has begun");
  }

  return p_dynamic_library_platform_symbol_get(library->platform_data, symbol, out_data);
}

NexusError *proteus_dynamic_library_symbol_inspect(PDynamicLibrary *library, const char *symbol, const void **out_data, uint_large *out_size) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(symbol != NULL, "symbol must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_data != NULL, "out_data must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_size != NULL, "out_size must not be NULL");

  *out_data = NULL;
  *out_size = 0U;

  if (library->destroying || library->mapped_data == NULL || library->platform_data == NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_SYMBOL_FAILURE, "Library destruction has begun");
  }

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

NexusError *p_dynamic_library_dependency_next(const PDynamicLibrary *library, uint64 *cursor, const char **out_name) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL && library->platform_data != NULL, "library must be inspectable");

  return p_dynamic_library_platform_dependency_next(library->platform_data, cursor, out_name);
}
