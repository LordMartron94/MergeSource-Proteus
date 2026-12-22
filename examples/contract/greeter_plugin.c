#include <nexus.h>
#include <proteus_plugin_api.h>

#include "greeter_api.h"

/* Proteus fills this with the host's functions before load runs. */
PROTEUS_IMPORT_DEFINE(ExampleLog);

static void greeter_greet(void *context, const char *name) {
  char line[128];

  (void)context;
  (void)stbsp_snprintf(line, (int)NEXUS_SIZEOF(line), "Hello, %s!", name);

  ExampleLog_import.write(ExampleLog_import.context, line);
}

/* The first member is the context; this plugin needs none. */
PROTEUS_EXPORT_DEFINE(ExampleGreeter) = {NULL, greeter_greet};

static NexusError *greeter_load(const ProteusState *state, void **out_user_data) {
  (void)state;

  *out_user_data = NULL;
  ExampleLog_import.write(ExampleLog_import.context, "greeter loaded");

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *greeter_unload(void *user_data) {
  (void)user_data;

  ExampleLog_import.write(ExampleLog_import.context, "greeter unloaded");

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static const ProteusPluginLifecycle greeter_lifecycle = {greeter_load, greeter_unload, NULL, NULL};

#define GREETER_REQUIRES(R) R(ExampleLog, PROTEUS_REQUIRED, PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0)))
#define GREETER_PROVIDES(P) P(ExampleGreeter)

PROTEUS_PLUGIN_DEFINE("Greeter", "com.example.greeter", PROTEUS_VERSION(1, 0, 0), GREETER_REQUIRES, GREETER_PROVIDES, greeter_lifecycle);
