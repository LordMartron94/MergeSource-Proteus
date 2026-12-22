#include <nexus.h>
#include <proteus_plugin_api.h>

static NexusError *p_trust_load(const ProteusState *state, void **out_user_data) {
  (void)state;
  *out_user_data = NULL;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *p_trust_unload(void *user_data) {
  (void)user_data;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static const ProteusPluginLifecycle p_trust_lifecycle = {p_trust_load, p_trust_unload, NULL, NULL};

PROTEUS_PLUGIN_DEFINE("Trust fixture", P_TRUST_IDENTIFIER, NEXUS_VERSION_PACK(0, 1, 0, 0), PROTEUS_NO_INTERFACES, PROTEUS_NO_INTERFACES,
                      p_trust_lifecycle);
