/*
Usage: counter_host <counter-1.1.0> <counter-1.2.0> <signer-public-key-hex>

Loads the first build, replaces it with the second while keeping its total, then
shows that a refused replacement leaves the running plugin in service.
*/
#include <nexus.h>
#include <echo.h>

#include <proteus.h>
#include <proteus_plugin_api.h>

#include "counter_api.h"

/* TRUE on success; otherwise prints the error with its causes. */
static boolean counter_host_check(NexusError *error) {
  NexusError *written;
  char        buffer[2048];

  if (error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    return TRUE;
  }

  if (nexus_program_errors_error_print(error, buffer, NEXUS_SIZEOF(buffer)) >= NEXUS_SIZEOF(buffer)) {
    buffer[NEXUS_SIZEOF(buffer) - 1U] = '\0';
  }

  /* Nothing is left to do if stderr itself fails. */
  written = nexus_stdio_stderr_write_formatted("%s\n", buffer);
  (void)written;

  return FALSE;
}

static void counter_host_report(ExampleCounter *counter, int32 amount) {
  int32 total = counter->add(counter->context, amount);

  (void)counter_host_check(nexus_stdio_stdout_write_formatted("build %d, total %d\n", (int)counter->build(counter->context), (int)total));
}

int main(int argc, char **argv) {
  EchoRuntime    *echo;
  EchoSink       *sink;
  ProteusRuntime *runtime;

  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;
  PPlugin                   *plugin;

  /* Proteus keeps this address and rewrites the table on replacement. */
  ExampleCounter counter = {NULL, NULL, NULL};

  NexusError *error;
  NexusPath   first;
  NexusPath   second;
  int         result = 1;

  if (argc != 4) {
    (void)counter_host_check(nexus_stdio_stderr_write_cstring("Usage: counter_host <counter-1.1.0> <counter-1.2.0> <signer-public-key-hex>\n"));

    return 1;
  }

  if (!counter_host_check(echo_runtime_create(NULL, &echo)) ||
      !counter_host_check(echo_sink_simple_terminal_create(NULL, NULL, NTP_MILLI_SECOND, &sink)) ||
      !counter_host_check(echo_runtime_sink_register(echo, sink)) || !counter_host_check(echo_runtime_start(echo))) {
    return 1;
  }

  runtime = proteus_runtime_create(echo, NULL);

  nexus_memory_object_clear(configuration);
  loader = proteus_plugin_loader_create(runtime, configuration);

  if (counter_host_check(proteus_plugin_loader_trusted_signer_add_from_string(loader, argv[3], "com.example.*"))) {
    PROTEUS_REQUIRE(loader, ExampleCounter, NULL, PROTEUS_REQUIRED);

    first  = nexus_filesystem_path_create(argv[1]);
    second = nexus_filesystem_path_create(argv[2]);

    if (counter_host_check(proteus_plugin_loader_plugin_load(loader, &first, &plugin))) {
      if (counter_host_check(PROTEUS_BIND(loader, plugin, ExampleCounter, &counter))) {
        counter_host_report(&counter, 5);

        /* No call into the plugin may be in progress during a replacement. */
        if (counter_host_check(proteus_plugin_loader_plugin_replace(loader, plugin, &second))) {
          counter_host_report(&counter, 5);

          /* An older version is refused unless allow_downgrade is set. */
          error = proteus_plugin_loader_plugin_replace(loader, plugin, &first);

          if (error->code == GLOBAL_PROTEUS_LIBRARY_REJECTED_VERSION) {
            (void)counter_host_check(nexus_stdio_stdout_write_cstring("downgrade refused\n"));
            counter_host_report(&counter, 5);
            result = 0;
          }
        }
      }

      if (!counter_host_check(proteus_plugin_loader_plugin_destroy(loader, plugin))) {
        return 1;
      }
    }
  }

  proteus_plugin_loader_destroy(loader);
  proteus_runtime_destroy(runtime);

  if (!counter_host_check(echo_runtime_close(echo))) {
    return 1;
  }

  echo_runtime_destroy(echo);

  return result;
}
