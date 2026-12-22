#include <nexus.h>

#include "../proteus_plugin_api.h"
#include "./p_internal.h"

/*
What a type spelling needs no listing for, qualifiers included.
*/
static const char *const p_plugin_schema_scalar_words[] = {
    "void",       "char",   "signed", "unsigned", "short",    "int",    "long",   "float",  "double",   "_Bool",     "bool",    "int8",
    "uint8",      "int16",  "uint16", "int32",    "uint32",   "int64",  "uint64", "real32", "real64",   "byte",      "boolean", "int_large",
    "uint_large", "size_t", "f_real", "const",    "volatile", "struct", "union",  "enum",   "restrict", "__restrict"};

/*
Summary: copy an entry out of bytes that need not be aligned.
*/
static ProteusSchemaEntry p_plugin_schema_entry_get(const PPluginSchema *schema, uint_large index) {
  ProteusSchemaEntry entry;

  nexus_memory_bytes_copy(schema->entries + (index * NEXUS_SIZEOF(entry)), &entry, NEXUS_SIZEOF(entry));

  return entry;
}

static const char *p_plugin_schema_blank_skip(const char *cursor) {
  while (*cursor == ' ' || (*cursor >= '\t' && *cursor <= '\r')) {
    cursor++;
  }

  return cursor;
}

/*
Summary: TRUE when two spellings differ in nothing but whitespace.
*/
static boolean p_plugin_schema_spelling_equals(const char *first, const char *second) {
  while (TRUE) {
    first  = p_plugin_schema_blank_skip(first);
    second = p_plugin_schema_blank_skip(second);

    if (*first != *second) {
      return FALSE;
    }

    if (*first == '\0') {
      return TRUE;
    }

    first++;
    second++;
  }
}

/*
Summary: take the next word of a spelling that names a type to be listed.
Params: cursor  in and out; word  out, empty after the last one
Returns: FALSE on punctuation other than '*', which no listed type explains.
*/
static boolean p_plugin_schema_word_next(const char **cursor, char word[PROTEUS_SCHEMA_TEXT_CAPACITY]) {
  const char *current = *cursor;
  uint_large  length;
  uint_large  i;

  while (TRUE) {
    current = p_plugin_schema_blank_skip(current);
    length  = 0;

    if (*current == '*') {
      current++;

      continue;
    }

    while (*current == '_' || (*current >= 'a' && *current <= 'z') || (*current >= 'A' && *current <= 'Z') || (*current >= '0' && *current <= '9')) {
      word[length++] = *current++;
    }

    word[length] = '\0';
    *cursor      = current;

    if (length == 0U) {
      return *current == '\0';
    }

    for (i = 0; i < NEXUS_SIZEOF(p_plugin_schema_scalar_words) / NEXUS_SIZEOF(p_plugin_schema_scalar_words[0]); i++) {
      if (nexus_strings_string_equals(word, p_plugin_schema_scalar_words[i])) {
        break;
      }
    }

    if (i == NEXUS_SIZEOF(p_plugin_schema_scalar_words) / NEXUS_SIZEOF(p_plugin_schema_scalar_words[0])) {
      return TRUE;
    }
  }
}

/*
Summary: TRUE when the spelled type is a scalar or one the schema lists.
*/
static boolean p_plugin_schema_spelling_covered(const PPluginSchema *schema, const char *spelling) {
  char       word[PROTEUS_SCHEMA_TEXT_CAPACITY];
  char       listed_word[PROTEUS_SCHEMA_TEXT_CAPACITY];
  uint_large index;

  if (!p_plugin_schema_word_next(&spelling, word)) {
    return FALSE;
  }

  if (word[0] == '\0') {
    return TRUE;
  }

  for (index = 0; index < schema->count; index++) {
    ProteusSchemaEntry entry  = p_plugin_schema_entry_get(schema, index);
    const char        *listed = entry.name;

    if ((entry.kind == PSK_STRUCT || entry.kind == PSK_OPAQUE) && p_plugin_schema_word_next(&listed, listed_word) &&
        nexus_strings_string_equals(word, listed_word)) {
      break;
    }
  }

  /* One name only: nothing else of the spelling is left unexplained. */
  return index < schema->count && p_plugin_schema_word_next(&spelling, word) && word[0] == '\0';
}

/*
Summary: TRUE when the text ends within its field; empty only if allowed.
*/
static boolean p_plugin_schema_text_validate(const char text[PROTEUS_SCHEMA_TEXT_CAPACITY], boolean empty_allowed) {
  return (empty_allowed && text[0] == '\0') || p_plugin_contract_string_validate(text, PROTEUS_SCHEMA_TEXT_CAPACITY);
}

/*
Summary: validate the group of entries at *index and move past it.
Description:
  TRUE when the entry there has that kind, ends its texts and is followed by as
  many entries of member_kind as it counts.
*/
static boolean p_plugin_schema_group_validate(const PPluginSchema *schema, uint_large *index, uint32 kind, uint32 member_kind,
                                              uint32 members_maximum) {
  ProteusSchemaEntry head;
  uint32             i;

  if (*index >= schema->count) {
    return FALSE;
  }

  head = p_plugin_schema_entry_get(schema, *index);

  if (head.kind != kind || head.count > members_maximum || head.count >= schema->count - *index || !p_plugin_schema_text_validate(head.name, FALSE) ||
      !p_plugin_schema_text_validate(head.spelling, kind != PSK_FUNCTION)) {
    return FALSE;
  }

  for (i = 1; i <= head.count; i++) {
    ProteusSchemaEntry member = p_plugin_schema_entry_get(schema, *index + i);

    if (member.kind != member_kind || !p_plugin_schema_text_validate(member.name, member_kind == PSK_PARAMETER) ||
        !p_plugin_schema_text_validate(member.spelling, FALSE)) {
      return FALSE;
    }
  }

  *index += head.count + 1U;

  return TRUE;
}

boolean p_plugin_schema_read(const void *record, uint_large record_size, uint32 function_count, PPluginSchema *out_schema) {
  PPluginSchema schema;
  uint_large    bytes;
  uint_large    index = 0;
  uint32        function;

  nexus_memory_object_clear(*out_schema);

  if (record_size == NEXUS_SIZEOF(ProteusInterfaceDeclaration)) {
    return TRUE;
  }

  if (record_size < NEXUS_SIZEOF(ProteusInterfaceDeclaration)) {
    return FALSE;
  }

  bytes = record_size - NEXUS_SIZEOF(ProteusInterfaceDeclaration);

  if (bytes % NEXUS_SIZEOF(ProteusSchemaEntry) != 0U || (bytes / NEXUS_SIZEOF(ProteusSchemaEntry)) - 1U > PROTEUS_INTERFACE_SCHEMA_ENTRIES_MAXIMUM) {
    return FALSE;
  }

  schema.entries = (const byte *)record + NEXUS_SIZEOF(ProteusInterfaceDeclaration);
  schema.count   = (bytes / NEXUS_SIZEOF(ProteusSchemaEntry)) - 1U;

  if (p_plugin_schema_entry_get(&schema, schema.count).kind != PSK_END) {
    return FALSE;
  }

  /* Without function schemas the entries begin with a type, or are none. */
  schema.functions = function_count == 0U || p_plugin_schema_entry_get(&schema, 0).kind == PSK_FUNCTION;

  for (function = 0; schema.functions && function < function_count; function++) {
    if (!p_plugin_schema_group_validate(&schema, &index, PSK_FUNCTION, PSK_PARAMETER, 8U)) {
      return FALSE;
    }
  }

  while (index < schema.count) {
    if (!p_plugin_schema_group_validate(&schema, &index, PSK_STRUCT, PSK_FIELD, PROTEUS_INTERFACE_SCHEMA_ENTRIES_MAXIMUM) &&
        !p_plugin_schema_group_validate(&schema, &index, PSK_OPAQUE, PSK_END, 0U)) {
      return FALSE;
    }
  }

  *out_schema = schema;

  return TRUE;
}

PPluginSchema p_plugin_schema_copy(const PPluginSchema *schema) {
  PPluginSchema copy = *schema;
  byte         *entries;

  if (schema->entries == NULL) {
    return copy;
  }

  entries = (byte *)nexus_memory_allocate((schema->count + 1U) * NEXUS_SIZEOF(ProteusSchemaEntry));
  nexus_memory_bytes_copy(schema->entries, entries, (schema->count + 1U) * NEXUS_SIZEOF(ProteusSchemaEntry));
  copy.entries = entries;
  copy.owned   = entries;

  return copy;
}

void p_plugin_schema_destroy(PPluginSchema *schema) {
  if (schema->owned != NULL) {
    nexus_memory_deallocate(schema->owned);
  }

  nexus_memory_object_clear(*schema);
}

/*
Summary: TRUE when two entries of one kind say the same.
*/
static boolean p_plugin_schema_entry_equals(const ProteusSchemaEntry *first, const ProteusSchemaEntry *second) {
  return first->kind == second->kind && first->count == second->count && first->size == second->size && first->offset == second->offset &&
         nexus_strings_string_equals(first->name, second->name) && p_plugin_schema_spelling_equals(first->spelling, second->spelling);
}

/*
Summary: the index of the struct of that name, or the number of entries.
*/
static uint_large p_plugin_schema_struct_index_get(const PPluginSchema *schema, const char *name) {
  uint_large index;

  for (index = 0; index < schema->count; index++) {
    ProteusSchemaEntry entry = p_plugin_schema_entry_get(schema, index);

    if (entry.kind == PSK_STRUCT && nexus_strings_string_equals(entry.name, name)) {
      break;
    }
  }

  return index;
}

boolean p_plugin_schema_match(const PPluginSchema *first, const PPluginSchema *second, uint32 function_count,
                              char out_name[PROTEUS_SCHEMA_TEXT_CAPACITY]) {
  uint_large index = 0;
  uint_large other;
  uint32     function;
  uint32     i;

  /* --- FUNCTIONS --- */

  for (function = 0; first->functions && second->functions && function < function_count; function++) {
    ProteusSchemaEntry head = p_plugin_schema_entry_get(first, index);

    nexus_memory_bytes_copy(head.name, out_name, PROTEUS_SCHEMA_TEXT_CAPACITY);

    /* The function itself, with its return type, then its parameters. */
    for (i = 0; i <= head.count; i++) {
      ProteusSchemaEntry mine   = p_plugin_schema_entry_get(first, index + i);
      ProteusSchemaEntry theirs = p_plugin_schema_entry_get(second, index + i);

      if (!p_plugin_schema_entry_equals(&mine, &theirs)) {
        return FALSE;
      }
    }

    index += head.count + 1U;
  }

  /* --- STRUCTS BOTH SIDES LIST --- */

  for (index = 0; index < first->count; index++) {
    ProteusSchemaEntry head = p_plugin_schema_entry_get(first, index);

    if (head.kind != PSK_STRUCT) {
      continue;
    }

    other = p_plugin_schema_struct_index_get(second, head.name);

    if (other == second->count) {
      continue;
    }

    nexus_memory_bytes_copy(head.name, out_name, PROTEUS_SCHEMA_TEXT_CAPACITY);

    for (i = 0; i <= head.count; i++) {
      ProteusSchemaEntry mine   = p_plugin_schema_entry_get(first, index + i);
      ProteusSchemaEntry theirs = p_plugin_schema_entry_get(second, other + i);

      if (!p_plugin_schema_entry_equals(&mine, &theirs)) {
        return FALSE;
      }
    }
  }

  return TRUE;
}

boolean p_plugin_schema_coverage_check(const PPluginSchema *schema, char out_spelling[PROTEUS_SCHEMA_TEXT_CAPACITY]) {
  uint_large index;

  for (index = 0; index < schema->count; index++) {
    ProteusSchemaEntry entry = p_plugin_schema_entry_get(schema, index);

    if ((entry.kind == PSK_FUNCTION || entry.kind == PSK_PARAMETER || entry.kind == PSK_FIELD) &&
        !p_plugin_schema_spelling_covered(schema, entry.spelling)) {
      nexus_memory_bytes_copy(entry.spelling, out_spelling, PROTEUS_SCHEMA_TEXT_CAPACITY);

      return FALSE;
    }
  }

  return TRUE;
}
