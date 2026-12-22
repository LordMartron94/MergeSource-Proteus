#include <nexus.h>
#include <proteus_plugin_api.h>

static NexusError *p_trust_load(void **out_user_data) {
  *out_user_data = NULL;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *p_trust_unload(void *user_data) {
  (void)user_data;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

PROTEUS_PLUGIN_DEFINE("Trust fixture", P_TRUST_IDENTIFIER, NEXUS_VERSION_PACK(0, 1, 0, 0), p_trust_load, p_trust_unload);
