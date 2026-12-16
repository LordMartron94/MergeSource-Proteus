#include <nexus.h>
#include <echo.h>

#include "../proteus.h"
#include "./p_internal.h"

ProteusRuntime *proteus_runtime_create(EchoRuntime *echo, EchoSystem *parent_system) {
  struct ProteusRuntime *runtime;
  NexusError            *error;

  NEXUS_PROGRAM_PRECONDITION(echo != NULL, "proteus_runtime_create: NULL echo");

  runtime              = (ProteusRuntime *)nexus_memory_allocate(NEXUS_SIZEOF(*runtime));
  runtime->echo        = echo;
  runtime->log_system  = NULL;
  runtime->log_context = NULL;

  error = echo_runtime_system_register(echo, PROTEUS_ECHO_LABEL, parent_system, &runtime->log_system);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }

  error = echo_context_create(echo, runtime->log_system, &runtime->log_context);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }

  return runtime;
}

void proteus_runtime_destroy(ProteusRuntime *runtime) {
  NexusError *error;

  NEXUS_PROGRAM_PRECONDITION(runtime != NULL, "proteus_runtime_destroy: NULL runtime");

  echo_context_destroy(runtime->log_context);
  error = echo_runtime_system_unregister(runtime->echo, runtime->log_system);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }

  nexus_memory_deallocate(runtime);
}

EchoSystem *proteus_runtime_echo_system_get(ProteusRuntime *runtime) {
  NEXUS_PROGRAM_PRECONDITION(runtime != NULL, "proteus_runtime_echo_system_get: NULL runtime");

  return runtime->log_system;
}

EchoContext *proteus_runtime_echo_context_get(ProteusRuntime *runtime) {
  NEXUS_PROGRAM_PRECONDITION(runtime != NULL, "proteus_runtime_echo_context_get: NULL runtime");

  return runtime->log_context;
}
