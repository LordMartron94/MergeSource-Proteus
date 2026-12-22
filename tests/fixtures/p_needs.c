#include <nexus.h>
#include <proteus_plugin_api.h>

#include "../p_dependency_test_api.h"

extern int32 p_needed_value_get(void);

__attribute__((constructor)) static void p_needs_construct(void) {
  p_dependency_tests_mark();
}

static NexusError *p_needs_load(const ProteusState *state, void **out_user_data) {
  (void)state;
  *out_user_data = NULL;

  NEXUS_PROGRAM_ASSERT(p_needed_value_get() == 73, "dependency must be linked");

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *p_needs_unload(void *user_data) {
  (void)user_data;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static const ProteusPluginLifecycle p_needs_lifecycle = {p_needs_load, p_needs_unload, NULL, NULL};

PROTEUS_PLUGIN_DEFINE("Dependency fixture", "proteus.test.dependency", NEXUS_VERSION_PACK(0, 1, 0, 0), PROTEUS_NO_INTERFACES, PROTEUS_NO_INTERFACES,
                      p_needs_lifecycle);
