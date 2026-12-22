#include <nexus.h>
#include <proteus_plugin_api.h>

#include "../p_version_test_api.h"

__attribute__((constructor)) static void p_version_construct(void) {
  p_version_tests_mark();
}

static NexusError *p_version_load(const ProteusState *state, void **out_user_data) {
  (void)state;
  *out_user_data = NULL;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *p_version_unload(void *user_data) {
  (void)user_data;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static const ProteusPluginLifecycle p_version_lifecycle = {p_version_load, p_version_unload, NULL, NULL};

PROTEUS_PLUGIN_DEFINE("Version fixture", "com.acme.version", PROTEUS_VERSION(1, 4, 2), PROTEUS_NO_INTERFACES, PROTEUS_NO_INTERFACES,
                      p_version_lifecycle);
