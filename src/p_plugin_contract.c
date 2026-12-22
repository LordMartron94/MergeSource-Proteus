#include <nexus.h>

#include "../proteus.h"
#include "../proteus_plugin_api.h"
#include "./p_internal.h"

boolean p_plugin_contract_string_validate(const char *string, uint_large capacity) {
  uint_large i;

  if (capacity == 0 || string[0] == '\0') {
    return FALSE;
  }

  for (i = 0; i < capacity; i++) {
    if (string[i] == '\0') {
      return TRUE;
    }
  }

  return FALSE;
}

/* Summary: copy and validate the record proteus_interface_<name> of the image. */
static NexusError *p_plugin_declaration_read(PDynamicLibrary *library, const char *name, ProteusInterfaceDeclaration *out_declaration,
                                             PPluginSchema *out_schema) {
  char symbol[NEXUS_SIZEOF(PROTEUS_INTERFACE_SYMBOL_PREFIX) + PROTEUS_INTERFACE_NAME_LENGTH_MAX];

  NexusError *error;
  const void *data;
  uint_large  size;
  uint_large  prefix_length = NEXUS_SIZEOF(PROTEUS_INTERFACE_SYMBOL_PREFIX) - 1U;

  nexus_memory_bytes_copy(PROTEUS_INTERFACE_SYMBOL_PREFIX, symbol, prefix_length);
  nexus_memory_bytes_copy(name, symbol + prefix_length, nexus_strings_string_length_get(name) + 1U);

  error = proteus_dynamic_library_symbol_inspect(library, symbol, &data, &size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_INVALID_CONTRACT, "interface record '%s' is not visible", symbol);
  }

  if (size < NEXUS_SIZEOF(*out_declaration)) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_CONTRACT, "interface record '%s' is incomplete", symbol);
  }

  nexus_memory_bytes_copy(data, out_declaration, NEXUS_SIZEOF(*out_declaration));

  if (out_declaration->record_size != size || out_declaration->function_count > PROTEUS_INTERFACE_FUNCTIONS_MAXIMUM ||
      !p_plugin_contract_string_validate(out_declaration->identifier, NEXUS_SIZEOF(out_declaration->identifier)) ||
      !p_plugin_schema_read(data, size, out_declaration->function_count, out_schema)) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_CONTRACT, "interface record '%s' is invalid", symbol);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *p_plugin_contract_read(PDynamicLibrary *library, NexusDataList **out_uses) {
  NexusError               *error;
  NexusDataList            *uses;
  const void               *data;
  uint_large                size;
  uint_large                count;
  uint_large                i;
  uint_large                earlier;
  ProteusPluginInterfaceUse record;
  PPluginContractUse        use;

  NEXUS_PROGRAM_PRECONDITION(library != NULL && out_uses != NULL, "Invalid contract arguments.");

  *out_uses = NULL;

  error = proteus_dynamic_library_symbol_inspect(library, PROTEUS_PLUGIN_INTERFACES_SYMBOL, &data, &size);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_WRAP(error, GLOBAL_PROTEUS_LIBRARY_INVALID_CONTRACT, "the interface list is not visible");
  }

  /* The last record is the zeroed one that ends the list. */
  if (size == 0U || size % NEXUS_SIZEOF(record) != 0U || (size / NEXUS_SIZEOF(record)) - 1U > PROTEUS_PLUGIN_INTERFACES_MAXIMUM) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_CONTRACT, "the interface list has an invalid size");
  }

  count = (size / NEXUS_SIZEOF(record)) - 1U;
  uses  = nexus_data_list_create(NEXUS_SIZEOF(use), count);

  for (i = 0; i < count; i++) {
    nexus_memory_bytes_copy((const byte *)data + (i * NEXUS_SIZEOF(record)), &record, NEXUS_SIZEOF(record));
    nexus_memory_object_clear(use);
    use.direction  = record.direction;
    use.presence   = record.presence;
    use.constraint = record.constraint;

    if ((use.direction != PROTEUS_INTERFACE_REQUIRES && use.direction != PROTEUS_INTERFACE_PROVIDES) || use.presence > PROTEUS_REQUIRED ||
        (use.direction == PROTEUS_INTERFACE_REQUIRES && !p_version_constraint_validate(&use.constraint)) ||
        !p_plugin_contract_string_validate(record.name, NEXUS_SIZEOF(record.name))) {
      error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_CONTRACT, "an interface record of the list is invalid");

      goto failure;
    }

    error = p_plugin_declaration_read(library, record.name, &use.declaration, &use.schema);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      goto failure;
    }

    for (earlier = 0; earlier < i; earlier++) {
      const PPluginContractUse *other = (const PPluginContractUse *)nexus_data_list_at_const(uses, earlier);

      if (other->direction == use.direction && nexus_strings_string_equals(other->declaration.identifier, use.declaration.identifier)) {
        error = NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_CONTRACT, "interface '%s' is listed twice", use.declaration.identifier);

        goto failure;
      }
    }

    (void)nexus_data_list_append(uses, &use);
  }

  *out_uses = uses;

  return NEXUS_PROGRAM_ERROR_SUCCESS();

failure:
  nexus_data_list_destroy(uses);

  return error;
}
