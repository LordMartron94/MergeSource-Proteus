#include <nexus.h>
#include <echo.h>

#include "../proteus.h"
#include "../proteus_plugin_api.h"
#include "./p_internal.h"

NexusError *proteus_library_create(ProteusRuntime *runtime, const NexusPath *path, PLibrary **out_library) {
  PLibrary *library;
  uint8     i;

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

  library          = (PLibrary *)nexus_memory_allocate(NEXUS_SIZEOF(*library));
  library->runtime = runtime;

  internal_error = nexus_filesystem_file_open(path, NFM_READ_BINARY, &library_file);
  if (internal_error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    nexus_memory_deallocate(library);
    return NEXUS_PROGRAM_ERRORS_FORWARD(internal_error);
  }

  internal_error = nexus_memory_map(library_file, path_info.size, NMP_EXEC, NMS_PRIVATE, (void **)&library->mapped_data, &library->mapped_data_size);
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

  if (!p_path_dynamic_library_is_supported_get(library)) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_UNRECOGNIZED_FORMAT, "path '%s' has an unrecognized format", path->buffer);
  }

  nexus_memory_bytes_copy(path, &library->plugin_path, NEXUS_SIZEOF(NexusPath));
  echo_debug(runtime->log_context, "successfully created library for path '%s'", path->buffer);

  *out_library = library;
  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *proteus_library_destroy(PLibrary *library) {
  NEXUS_PROGRAM_PRECONDITION(library != NULL, "library must not be NULL");

  nexus_memory_unmap(library->mapped_data, library->mapped_data_size); /* TODO: handle internal error. */

  nexus_memory_deallocate(library);
  return NEXUS_PROGRAM_ERROR_SUCCESS();
}
