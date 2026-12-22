#include <stddef.h>
#include <stdint.h>

#include <nexus.h>
#include "../proteus_plugin_api.h"
#include "../proteus.h"
#include "./p_internal.h"

typedef struct PPluginSignatureRange {
  uint64 offset;
  uint64 size;
} PPluginSignatureRange;

static boolean p_plugin_signature_range_get(const void *library_data, uint64 library_size, const void *data, uint64 size,
                                            PPluginSignatureRange *out_range) {
  uintptr_t base;
  uintptr_t address;
  uint64    offset;

  if (library_data == NULL || data == NULL || library_size > UINT_LARGE_MAX_VAL || (uint64)(size_t)library_size != library_size) {
    return FALSE;
  }

  base    = (uintptr_t)library_data;
  address = (uintptr_t)data;

  if (address < base) {
    return FALSE;
  }

  offset = (uint64)(address - base);

  if (offset > library_size || size > library_size - offset) {
    return FALSE;
  }

  out_range->offset = offset;
  out_range->size   = size;

  return TRUE;
}

static NexusError *p_plugin_signature_ranges_get(const void *library_data, uint64 library_size, const void *metadata_data, uint_large metadata_size,
                                                 const void *signature_data, uint_large signature_size, PPluginSignatureRange *out_metadata,
                                                 PPluginSignatureRange *out_signature) {
  if (metadata_size < NEXUS_SIZEOF(ProteusPluginMetadata) || signature_size != NEXUS_SIZEOF(ProteusPluginSignature) ||
      !p_plugin_signature_range_get(library_data, library_size, metadata_data, metadata_size, out_metadata) ||
      !p_plugin_signature_range_get(library_data, library_size, signature_data, signature_size, out_signature)) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "Invalid plugin signature or metadata range.");
  }

  if (out_metadata->offset < out_signature->offset + out_signature->size && out_signature->offset < out_metadata->offset + out_metadata->size) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "Plugin metadata and signature overlap.");
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *p_plugin_signature_record_read(const void *library_data, uint64 library_size, const void *metadata_data, uint_large metadata_size,
                                           const void *signature_data, uint_large signature_size, ProteusPluginSignature *out_record,
                                           boolean *out_present) {
  static const byte      zero_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE] = {0};
  static const byte      zero_signature[NEXUS_SIGNATURE_ED25519_SIZE]      = {0};
  PPluginSignatureRange  metadata_range;
  PPluginSignatureRange  signature_range;
  ProteusPluginSignature record;
  NexusError            *error;
  boolean                key_present;
  boolean                signature_present;

  NEXUS_PROGRAM_PRECONDITION_ALWAYS(out_record != NULL && out_present != NULL, "Invalid signature outputs.");
  *out_present = FALSE;
  error = p_plugin_signature_ranges_get(library_data, library_size, metadata_data, metadata_size, signature_data, signature_size, &metadata_range,
                                        &signature_range);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  nexus_memory_bytes_copy(signature_data, &record, NEXUS_SIZEOF(record));

  if (record.format_version != PROTEUS_SIGNATURE_FORMAT_VERSION || record.structure_size != NEXUS_SIZEOF(record) ||
      record.algorithm != PROTEUS_SIGNATURE_ALGORITHM_ED25519) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "Unsupported plugin signature record.");
  }

  key_present       = !nexus_hash_equal_constant_time(record.public_key, zero_key, sizeof(zero_key));
  signature_present = !nexus_hash_equal_constant_time(record.signature, zero_signature, sizeof(zero_signature));

  if (key_present != signature_present) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_SIGNATURE, "Incomplete plugin signature record.");
  }

  *out_record  = record;
  *out_present = signature_present;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *p_plugin_signature_message_get(const void *library_data, uint64 library_size, const void *metadata_data, uint_large metadata_size,
                                           const void *signature_data, uint_large signature_size, byte out_message[P_PLUGIN_SIGNATURE_MESSAGE_SIZE]) {
  static const byte     zeros[NEXUS_SIGNATURE_ED25519_SIZE] = {0};
  PPluginSignatureRange metadata_range;
  PPluginSignatureRange signature_range;
  PPluginSignatureRange ranges[2];
  PPluginSignatureRange temporary;
  NexusHashContext     *context;
  NexusError           *error;
  const byte           *data   = (const byte *)library_data;
  uint64                cursor = 0;
  uint_large            i;
  byte                  digest[NEXUS_HASH_SHA256_SIZE];

  NEXUS_PROGRAM_PRECONDITION_ALWAYS(out_message != NULL, "Signature message output is required.");
  error = p_plugin_signature_ranges_get(library_data, library_size, metadata_data, metadata_size, signature_data, signature_size, &metadata_range,
                                        &signature_range);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  /* Only the two payload fields are excluded; their locations and all header
     fields, including the public key, are covered by the signed digest. */
  ranges[0].offset = metadata_range.offset + NEXUS_OFFSETOF(ProteusPluginMetadata, sha256_hash_integrity);
  ranges[0].size   = NEXUS_HASH_SHA256_SIZE;
  ranges[1].offset = signature_range.offset + NEXUS_OFFSETOF(ProteusPluginSignature, signature);
  ranges[1].size   = NEXUS_SIGNATURE_ED25519_SIZE;

  if (ranges[1].offset < ranges[0].offset) {
    temporary = ranges[0];
    ranges[0] = ranges[1];
    ranges[1] = temporary;
  }

  error = nexus_hash_context_create(NHA_SHA256, &context);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  for (i = 0; i < 2; i++) {
    error = nexus_hash_context_update(context, data + cursor, (uint_large)(ranges[i].offset - cursor));

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      goto cleanup;
    }

    error = nexus_hash_context_update(context, zeros, (uint_large)ranges[i].size);

    if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
      goto cleanup;
    }

    cursor = ranges[i].offset + ranges[i].size;
  }

  error = nexus_hash_context_update(context, data + cursor, (uint_large)(library_size - cursor));

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    goto cleanup;
  }

  error = nexus_hash_context_finalize(context, digest, sizeof(digest));

  if (error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    nexus_memory_bytes_copy(P_PLUGIN_SIGNATURE_DOMAIN, out_message, NEXUS_SIZEOF(P_PLUGIN_SIGNATURE_DOMAIN) - 1U);
    nexus_memory_bytes_copy(digest, out_message + NEXUS_SIZEOF(P_PLUGIN_SIGNATURE_DOMAIN) - 1U, sizeof(digest));
  }

cleanup:
  nexus_hash_context_destroy(context);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERRORS_FORWARD(error);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}
