/*
What the test programs share.
*/
#pragma once

#include <nexus.h>

#include <proteus.h>

static NEXUS_MAYBE_UNUSED void p_test_error_check(NexusError *error) {
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }
}

/*
Summary: a loader that admits unsigned fixtures, for tests of other checks.
*/
static NEXUS_MAYBE_UNUSED PPluginLoader *p_test_unauthenticated_loader_create(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;

  nexus_memory_object_clear(configuration);
  configuration.security_policy.allow_unauthenticated = TRUE;

  return proteus_plugin_loader_create(runtime, configuration);
}
