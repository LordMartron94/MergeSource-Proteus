#include <nexus.h>
#include <echo.h>

#include "../proteus.h"
#include "./p_internal.h"

#if NEXUS_PLATFORM_LINUX
#  include <elf.h>

typedef enum ProteusBitsKind {
  PBK_32_BITS,
  PBK_64_BITS,

  PBK_COUNT
} ProteusBitsKind;

boolean p_path_dynamic_library_is_supported_get(const PLibrary *library) {
  ProteusBitsKind bits_kind;

  NexusByteReader reader;

  /* --- SIZE 1 --- */
  if (library->mapped_data_size < 6) { /* need at least 6 bytes */
    return FALSE;
  }

  /* --- MAGIC --- */
  {
    uint32 magic = nexus_bits_uint32_from_bytes_msb(library->mapped_data);
    if (magic != 0x7F454C46)
      return FALSE; /* Unmatching magic. */
  }

  /* --- CLASS --- */
  if ((uint8)(library->mapped_data[4]) == ELFCLASS32) {
    bits_kind = PBK_32_BITS;

    /* --- SIZE 2 --- */
    if (library->mapped_data_size < 52) {
      return FALSE;
    }
  } else if ((uint8)(library->mapped_data[4]) == ELFCLASS64) {
    bits_kind = PBK_64_BITS;

    /* --- SIZE 2 --- */
    if (library->mapped_data_size < 64) {
      return FALSE;
    }
  } else {
    return FALSE; /* Must be 32 bit (1) or 64 bit (2)*/
  }

  /* --- ENDIANNESS --- */
  if ((uint8)(library->mapped_data[5]) == ELFDATA2LSB) {
    nexus_bits_reader_initialize(&reader, NBO_LSB);
  } else if ((uint8)(library->mapped_data[5]) == ELFDATA2MSB) {
    nexus_bits_reader_initialize(&reader, NBO_MSB);
  } else {
    return FALSE; /* Must be Little-Endian (1) or Big-Endian (2)*/
  }

  /* --- TYPE --- */
  {
    uint16 type = nexus_bits_reader_uint16_read(&reader, &library->mapped_data[0x10]);

    if (type != ET_DYN) {
      return FALSE; /* Not a dynamic library. */
    }
  }

  /* --- File Header Info & Parsing --- */
  {
    uint64 file_offset;
    uint16 entry_size;
    uint16 entry_count;

    uint16 i;

    boolean dynamic_found;
    uint64  dynamic_offset;
    uint64  dynamic_size;

    if (bits_kind == PBK_32_BITS) {
      file_offset = nexus_bits_reader_uint32_read(&reader, &library->mapped_data[0x1C]);
      entry_size  = nexus_bits_reader_uint16_read(&reader, &library->mapped_data[0x2A]);
      entry_count = nexus_bits_reader_uint16_read(&reader, &library->mapped_data[0x2C]);

      if (entry_size < 32) {
        return FALSE;
      }
    } else {
      file_offset = nexus_bits_reader_uint64_read(&reader, &library->mapped_data[0x20]);
      entry_size  = nexus_bits_reader_uint16_read(&reader, &library->mapped_data[0x36]);
      entry_count = nexus_bits_reader_uint16_read(&reader, &library->mapped_data[0x38]);

      if (entry_size < 56) {
        return FALSE;
      }
    }

    if (entry_count == PN_XNUM) {
      return FALSE; /* TODO: support this */
    }

    if (file_offset == 0) {
      return FALSE; /* Contains no programs. */
    }

    if (file_offset > library->mapped_data_size || ((uint64)entry_size * entry_count) > library->mapped_data_size - file_offset) {
      return FALSE;
    }

    dynamic_found = FALSE;

    /* --- Dynamic Segment Location --- */
    for (i = 0; i < entry_count; i++) {
      uint64 segment_start = (file_offset + ((uint64)entry_size * i));

      if (nexus_bits_reader_uint32_read(&reader, &library->mapped_data[segment_start + 0x00]) == PT_DYNAMIC) {
        if (bits_kind == PBK_32_BITS) {
          dynamic_offset = nexus_bits_reader_uint32_read(&reader, &library->mapped_data[segment_start + 0x04]);
          dynamic_size   = nexus_bits_reader_uint32_read(&reader, &library->mapped_data[segment_start + 0x10]);
        } else {
          dynamic_offset = nexus_bits_reader_uint64_read(&reader, &library->mapped_data[segment_start + 0x08]);
          dynamic_size   = nexus_bits_reader_uint64_read(&reader, &library->mapped_data[segment_start + 0x20]);
        }

        dynamic_found = TRUE;
        break;
      }
    }

    if (!dynamic_found)
      return FALSE;

    if (dynamic_offset > library->mapped_data_size || dynamic_size > library->mapped_data_size - dynamic_offset) {
      return FALSE;
    }

    {
      boolean null_found;

      uint64 cursor = 0;
      null_found    = FALSE;
      for (;;) {
        int64  dynamic_tag;
        uint64 dynamic_value;

        if (bits_kind == PBK_32_BITS) {
          if ((dynamic_size - cursor) < 8) {
            break;
          }

          dynamic_tag   = nexus_bits_reader_int32_read(&reader, &library->mapped_data[dynamic_offset + cursor + 0x00]);
          dynamic_value = nexus_bits_reader_uint32_read(&reader, &library->mapped_data[dynamic_offset + cursor + 0x04]);

          cursor += 8;
        } else {
          if ((dynamic_size - cursor) < 16) {
            break;
          }

          dynamic_tag   = nexus_bits_reader_int64_read(&reader, &library->mapped_data[dynamic_offset + cursor + 0x00]);
          dynamic_value = nexus_bits_reader_uint64_read(&reader, &library->mapped_data[dynamic_offset + cursor + 0x08]);

          cursor += 16;
        }

        if (dynamic_tag == DT_NULL) {
          null_found = TRUE;
          break; /* NULL */
        }

        if (dynamic_tag == DT_FLAGS_1) {
          if ((dynamic_value & DF_1_PIE) != 0) {
            return FALSE;
          }
        }
      }

      if (!null_found) {
        return FALSE;
      }
    }
  }

  return TRUE;
}

#endif