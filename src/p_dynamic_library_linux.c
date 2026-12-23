#include <nexus.h>

#include "../proteus.h"
#include "./p_internal.h"

#if NEXUS_PLATFORM_LINUX
#  include <dlfcn.h>
#  include <elf.h>

/* Three decimal characters per byte bound a nonnegative int32 descriptor. */
#  define P_DYNAMIC_LIBRARY_DESCRIPTOR_PATH_CAPACITY (NEXUS_SIZEOF("/proc/self/fd/") + (NEXUS_SIZEOF(int32) * 3U))

typedef enum ProteusBitsKind {
  PBK_32_BITS,
  PBK_64_BITS,

  PBK_COUNT
} ProteusBitsKind;

struct PDynamicLibraryPlatformData {
  const NexusPath *library_path;
  char             load_path[P_DYNAMIC_LIBRARY_DESCRIPTOR_PATH_CAPACITY];

  NexusByteReader reader;

  const byte *mapped_data;
  uint_large  mapped_data_size;

  uint64 program_offset;
  uint16 program_entry_size;
  uint16 program_entry_count;
  uint64 dynamic_offset;
  uint64 dynamic_size;

  void *dl_file;
};

/* manual/reference: https://refspecs.linuxfoundation.org/elf/elf.pdf */

/*
Summary: read the entry at *cursor, a byte offset into the dynamic table, and
move past it. FALSE when no whole entry is left.
*/
static boolean p_dynamic_library_platform_dynamic_entry_next(NexusByteReader *reader, const byte *table, uint64 table_size, uint64 *cursor,
                                                             int64 *out_tag, uint64 *out_value) {
#  if NEXUS_ARCHITECTURE_BITS_NATIVE == 32
  if (table_size - *cursor < 8) {
    return FALSE;
  }

  *out_tag   = nexus_bits_reader_int32_read(reader, table + *cursor);
  *out_value = nexus_bits_reader_uint32_read(reader, table + *cursor + 4);
  *cursor += 8;
#  else
  if (table_size - *cursor < 16) {
    return FALSE;
  }

  *out_tag   = nexus_bits_reader_int64_read(reader, table + *cursor);
  *out_value = nexus_bits_reader_uint64_read(reader, table + *cursor + 8);
  *cursor += 16;
#  endif

  return TRUE;
}

NexusError *p_dynamic_library_platform_initialize(const NexusPath *library_path, const byte *mapped_data, uint_large mapped_data_size,
                                                  NexusFileHandle *load_snapshot, PDynamicLibraryPlatformData **out_platform_data) {
  ProteusBitsKind bits_kind;
  NexusByteReader reader;

  PDynamicLibraryPlatformData *platform_data;
  uint64                       file_offset;
  uint16                       entry_size;
  uint16                       entry_count;
  uint64                       dynamic_offset;
  uint64                       dynamic_size;

  NEXUS_PROGRAM_PRECONDITION(library_path != NULL, "library_path must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(mapped_data != NULL, "mapped_data must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_platform_data != NULL, "out_platform_data must not be NULL");

  *out_platform_data = NULL;

  /* --- SIZE 1 --- */
  if (mapped_data_size < 6) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Incomplete ELF identification.");
  }

  /* --- MAGIC --- */
  {
    uint32 magic = nexus_bits_uint32_from_bytes_msb(mapped_data);

    if (magic != 0x7F454C46) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Invalid ELF magic.");
    }
  }

  /* --- CLASS --- */
  if (mapped_data[4] == ELFCLASS32) {
#  if NEXUS_ARCHITECTURE_BITS_NATIVE == 64
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Trying to load 32-bit library into 64-bit target.");
#  endif

    bits_kind = PBK_32_BITS;

    if (mapped_data_size < 52) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Incomplete ELF32 header.");
    }
  } else if (mapped_data[4] == ELFCLASS64) {
#  if NEXUS_ARCHITECTURE_BITS_NATIVE == 32
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Trying to load 64-bit library into 32-bit target.");
#  endif

    bits_kind = PBK_64_BITS;

    if (mapped_data_size < 64) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Incomplete ELF64 header.");
    }
  } else {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Invalid ELF class.");
  }

  /* --- ENDIANNESS --- */
  if (mapped_data[5] == ELFDATA2LSB) {
#  if NEXUS_ARCH_BIG_ENDIAN
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Trying to load little-endian library into big-endian target. ");
#  endif
    nexus_bits_reader_initialize(&reader, NBO_LSB);
  } else if (mapped_data[5] == ELFDATA2MSB) {
#  if !NEXUS_ARCH_BIG_ENDIAN
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Trying to load big-endian library into little-endian target. ");
#  endif
    nexus_bits_reader_initialize(&reader, NBO_MSB);
  } else {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Invalid ELF byte order.");
  }

  /* --- ARCHITECTURE --- */
  {
    uint16  machine = nexus_bits_reader_uint16_read(&reader, &mapped_data[0x12]);
    boolean machine_matches;

#  if NEXUS_ARCH == NEXUS_ARCH_X86_32
    machine_matches = (machine == EM_386);
#  elif NEXUS_ARCH == NEXUS_ARCH_X86_64
    machine_matches = (machine == EM_X86_64);
#  elif NEXUS_ARCH >= NEXUS_ARCH_ARM2 && NEXUS_ARCH <= NEXUS_ARCH_ARM7S
    machine_matches = (machine == EM_ARM);
#  elif NEXUS_ARCH == NEXUS_ARCH_ARM64
    machine_matches = (machine == EM_AARCH64);
#  elif NEXUS_ARCH == NEXUS_ARCH_MIPS
    machine_matches = (machine == EM_MIPS);
#  elif NEXUS_ARCH == NEXUS_ARCH_SUPERH
    machine_matches = (machine == EM_SH);
#  elif NEXUS_ARCH == NEXUS_ARCH_POWERPC || NEXUS_ARCH == NEXUS_ARCH_POWERPC64
#    if NEXUS_ARCHITECTURE_BITS_NATIVE == 64
    machine_matches = (machine == EM_PPC64);
#    else
    machine_matches = (machine == EM_PPC);
#    endif
#  elif NEXUS_ARCH == NEXUS_ARCH_SPARC
#    if NEXUS_ARCHITECTURE_BITS_NATIVE == 64
    machine_matches = (machine == EM_SPARCV9);
#    else
    machine_matches = (machine == EM_SPARC || machine == EM_SPARC32PLUS);
#    endif
#  elif NEXUS_ARCH == NEXUS_ARCH_M68K
    machine_matches = (machine == EM_68K);
#  elif NEXUS_ARCH == NEXUS_ARCH_RISCV32 || NEXUS_ARCH == NEXUS_ARCH_RISCV64
    machine_matches = (machine == EM_RISCV);
#  else
    NEXUS_PLATFORM_UNSUPPORTED_RAISE("ELF machine validation");
    machine_matches = FALSE;
#  endif

    if (!machine_matches) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "ELF machine does not match target architecture.");
    }
  }

  /* --- TYPE --- */
  {
    uint16 type = nexus_bits_reader_uint16_read(&reader, &mapped_data[0x10]);

    if (type != ET_DYN) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "ELF object is not ET_DYN.");
    }
  }

  /* --- FILE HEADER INFO & PARSING --- */
  {
    uint16 i;

    boolean dynamic_found;

    if (bits_kind == PBK_32_BITS) {
      file_offset = nexus_bits_reader_uint32_read(&reader, &mapped_data[0x1C]);
      entry_size  = nexus_bits_reader_uint16_read(&reader, &mapped_data[0x2A]);
      entry_count = nexus_bits_reader_uint16_read(&reader, &mapped_data[0x2C]);

      if (entry_size < 32) {
        return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Invalid ELF32 program header entry size.");
      }
    } else {
      file_offset = nexus_bits_reader_uint64_read(&reader, &mapped_data[0x20]);
      entry_size  = nexus_bits_reader_uint16_read(&reader, &mapped_data[0x36]);
      entry_count = nexus_bits_reader_uint16_read(&reader, &mapped_data[0x38]);

      if (entry_size < 56) {
        return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Invalid ELF64 program header entry size.");
      }
    }

    if (entry_count == PN_XNUM) {
      /* TODO: support extended program header numbering. */
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Extended program header numbering is unsupported.");
    }

    if (file_offset == 0) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "ELF object contains no program header table.");
    }

    if (file_offset > mapped_data_size || ((uint64)entry_size * entry_count) > mapped_data_size - file_offset) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Program header table exceeds file bounds.");
    }

    dynamic_found = FALSE;

    /* --- DYNAMIC SEGMENT LOCATION --- */
    for (i = 0; i < entry_count; i++) {
      uint64 segment_start = file_offset + ((uint64)entry_size * i);

      if (nexus_bits_reader_uint32_read(&reader, &mapped_data[segment_start + 0x00]) == PT_DYNAMIC) {
        if (bits_kind == PBK_32_BITS) {
          dynamic_offset = nexus_bits_reader_uint32_read(&reader, &mapped_data[segment_start + 0x04]);
          dynamic_size   = nexus_bits_reader_uint32_read(&reader, &mapped_data[segment_start + 0x10]);
        } else {
          dynamic_offset = nexus_bits_reader_uint64_read(&reader, &mapped_data[segment_start + 0x08]);
          dynamic_size   = nexus_bits_reader_uint64_read(&reader, &mapped_data[segment_start + 0x20]);
        }

        dynamic_found = TRUE;
        break;
      }
    }

    if (!dynamic_found) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "ELF object contains no dynamic segment.");
    }

    if (dynamic_offset > mapped_data_size || dynamic_size > mapped_data_size - dynamic_offset) {
      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Dynamic segment exceeds file bounds.");
    }

    /* --- DYNAMIC SEGMENT PARSING --- */
    {
      boolean null_found;
      uint64  cursor;
      int64   dynamic_tag;
      uint64  dynamic_value;

      cursor     = 0;
      null_found = FALSE;

      for (;;) {
        if (!p_dynamic_library_platform_dynamic_entry_next(&reader, &mapped_data[dynamic_offset], dynamic_size, &cursor, &dynamic_tag,
                                                           &dynamic_value)) {
          break;
        }

        if (dynamic_tag == DT_NULL) {
          null_found = TRUE;
          break;
        }

        if (dynamic_tag == DT_FLAGS_1) {
          if ((dynamic_value & DF_1_PIE) != 0) {
            return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "ELF object is a position-independent executable.");
          }
        }
      }

      if (!null_found) {
        return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Dynamic segment lacks a terminator.");
      }
    }
  }

  /* --- PLATFORM DATA --- */
  platform_data                      = (PDynamicLibraryPlatformData *)nexus_memory_allocate(NEXUS_SIZEOF(*platform_data));
  platform_data->reader              = reader;
  platform_data->library_path        = library_path;
  platform_data->mapped_data         = mapped_data;
  platform_data->mapped_data_size    = mapped_data_size;
  platform_data->program_offset      = file_offset;
  platform_data->program_entry_size  = entry_size;
  platform_data->program_entry_count = entry_count;
  platform_data->dynamic_offset      = dynamic_offset;
  platform_data->dynamic_size        = dynamic_size;
  platform_data->dl_file             = NULL;
  platform_data->load_path[0]        = '\0';

  /* Signing/sealing tools inspect their writable artifacts without granting
     this structural parser a native-load capability. */
  if (load_snapshot != NULL) {
    int32 descriptor = nexus_filesystem_file_descriptor_get(load_snapshot);
    int   written    = stbsp_snprintf(platform_data->load_path, (int)NEXUS_SIZEOF(platform_data->load_path), "/proc/self/fd/%d", (int)descriptor);

    if (descriptor < 0 || written < 0 || (uint_large)written >= NEXUS_SIZEOF(platform_data->load_path)) {
      nexus_memory_deallocate(platform_data);

      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "Cannot bind executable snapshot descriptor");
    }
  }

  *out_platform_data = platform_data;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

void p_dynamic_library_platform_deinitialize(PDynamicLibraryPlatformData *platform_data) {
  NEXUS_PROGRAM_PRECONDITION(platform_data != NULL, "platform_data must not be NULL");

  nexus_memory_deallocate(platform_data);
}

NexusError *p_dynamic_library_platform_load(PDynamicLibraryPlatformData *platform_data) {
  void       *resident;
  const char *native_error;

  NEXUS_PROGRAM_PRECONDITION(platform_data != NULL, "platform_data must not be NULL");

  if (platform_data->load_path[0] == '\0') {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "Inspection-only library has no executable snapshot");
  }

  /* The native loader matches names against resident objects before opening
     the descriptor. A hit would execute an image other than the admitted one. */
  (void)dlerror();
  resident     = dlopen(platform_data->load_path, RTLD_NOW | RTLD_LOCAL | RTLD_NOLOAD);
  native_error = dlerror();

  if (resident != NULL) {
    (void)dlclose(resident);

    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE,
                                       "cannot load library '%s': another resident image already uses its snapshot alias",
                                       platform_data->library_path->buffer);
  }

  if (native_error != NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "cannot confirm snapshot alias for '%s': %s",
                                       platform_data->library_path->buffer, native_error);
  }

  platform_data->dl_file = dlopen(platform_data->load_path, RTLD_NOW | RTLD_LOCAL);

  if (platform_data->dl_file == NULL) {
    native_error = dlerror();

    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "failure loading library '%s': %s", platform_data->library_path->buffer,
                                       native_error != NULL ? native_error : "unknown native loader failure");
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *p_dynamic_library_platform_unload(PDynamicLibraryPlatformData *platform_data) {
  void       *resident;
  const char *native_error;

  NEXUS_PROGRAM_PRECONDITION(platform_data != NULL, "platform_data must not be NULL");

  if (platform_data->dl_file != NULL) {
    (void)dlerror();

    if (dlclose(platform_data->dl_file) != 0) {
      native_error = dlerror();

      return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_UNLOAD_FAILURE, "failure unloading library '%s': %s",
                                         platform_data->library_path->buffer, native_error != NULL ? native_error : "unknown native loader failure");
    }

    platform_data->dl_file = NULL;
  }

  /* A successful close can leave NODELETE/TLS/other-reference images resident.
     Keep this alias reserved until a no-load probe proves it is retired. A
     retained probe owns exactly one reference, consumed by the next retry. */
  (void)dlerror();
  resident     = dlopen(platform_data->load_path, RTLD_NOW | RTLD_LOCAL | RTLD_NOLOAD);
  native_error = dlerror();

  if (resident != NULL) {
    platform_data->dl_file = resident;

    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_RESIDENT, "library '%s' remains resident; executable snapshot ownership is retained",
                                       platform_data->library_path->buffer);
  }

  if (native_error != NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_UNLOAD_FAILURE, "cannot confirm snapshot retirement for '%s': %s",
                                       platform_data->library_path->buffer, native_error);
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *p_dynamic_library_platform_symbol_get(PDynamicLibraryPlatformData *platform_data, const char *symbol, void **out_data) {
  void       *symbol_data;
  const char *error;

  NEXUS_PROGRAM_PRECONDITION(platform_data != NULL, "platform_data must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(symbol != NULL, "symbol must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_data != NULL, "out_data must not be NULL");

  *out_data = NULL;

  if (platform_data->dl_file == NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_SYMBOL_FAILURE, "Library '%s' is not loaded.", platform_data->library_path->buffer);
  }

  (void)dlerror();
  symbol_data = dlsym(platform_data->dl_file, symbol);
  error       = dlerror();

  if (error != NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_SYMBOL_FAILURE, "failure retrieving symbol '%s' from library '%s': %s", symbol,
                                       platform_data->library_path->buffer, error);
  }

  *out_data = symbol_data;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

/* A virtual address is not a file offset. Return only the bytes backed by a
 * PT_LOAD segment, never its zero-filled memory tail. The output span ends at
 * the segment's file-backed boundary. Reject ambiguous overlapping mappings. */
static boolean p_dynamic_library_platform_address_resolve(PDynamicLibraryPlatformData *platform_data, uint64 address, const byte **out_data,
                                                          uint64 *out_size) {
  NexusByteReader *reader = &platform_data->reader;
  uint16           i;
  boolean          found = FALSE;

  *out_data = NULL;
  *out_size = 0;

  for (i = 0; i < platform_data->program_entry_count; i++) {
    const byte *header;
    uint64      offset;
    uint64      virtual_address;
    uint64      file_size;
    uint64      memory_size;
    uint64      relative_offset;

    header = &platform_data->mapped_data[platform_data->program_offset + ((uint64)platform_data->program_entry_size * i)];

    if (nexus_bits_reader_uint32_read(reader, header) != PT_LOAD) {
      continue;
    }

#  if NEXUS_ARCHITECTURE_BITS_NATIVE == 32
    offset          = nexus_bits_reader_uint32_read(reader, header + 0x04);
    virtual_address = nexus_bits_reader_uint32_read(reader, header + 0x08);
    file_size       = nexus_bits_reader_uint32_read(reader, header + 0x10);
    memory_size     = nexus_bits_reader_uint32_read(reader, header + 0x14);
#  else
    offset          = nexus_bits_reader_uint64_read(reader, header + 0x08);
    virtual_address = nexus_bits_reader_uint64_read(reader, header + 0x10);
    file_size       = nexus_bits_reader_uint64_read(reader, header + 0x20);
    memory_size     = nexus_bits_reader_uint64_read(reader, header + 0x28);
#  endif

    if (offset > platform_data->mapped_data_size || file_size > platform_data->mapped_data_size - offset || file_size > memory_size) {
      return FALSE;
    }

    if (address < virtual_address) {
      continue;
    }

    relative_offset = address - virtual_address;

    if (relative_offset >= file_size) {
      continue;
    }

    if (found) {
      return FALSE;
    }

    *out_data = &platform_data->mapped_data[offset + relative_offset];
    *out_size = file_size - relative_offset;
    found     = TRUE;
  }

  return found;
}

/* --- DEPENDENCY INSPECTION --- */

/*
Summary: TRUE when every PT_LOAD takes whole pages of its own, in address order.
Description:
  The native loader maps and zero-fills by the page, so a later segment that
  shares one replaces bytes of an earlier segment that were read from the file.
*/
static boolean p_dynamic_library_platform_segments_separate(PDynamicLibraryPlatformData *platform_data) {
  NexusByteReader *reader = &platform_data->reader;
  uint64           page   = nexus_memory_page_size_get();
  uint64           taken  = 0; /* The end of the last page of the segments so far. */
  uint16           i;

  for (i = 0; i < platform_data->program_entry_count; i++) {
    const byte *header = &platform_data->mapped_data[platform_data->program_offset + ((uint64)platform_data->program_entry_size * i)];
    uint64      address;
    uint64      memory_size;

    if (nexus_bits_reader_uint32_read(reader, header) != PT_LOAD) {
      continue;
    }

#  if NEXUS_ARCHITECTURE_BITS_NATIVE == 32
    address     = nexus_bits_reader_uint32_read(reader, header + 0x08);
    memory_size = nexus_bits_reader_uint32_read(reader, header + 0x14);
#  else
    address     = nexus_bits_reader_uint64_read(reader, header + 0x10);
    memory_size = nexus_bits_reader_uint64_read(reader, header + 0x28);
#  endif

    if (address - (address % page) < taken || address > ~(uint64)0 - page || memory_size > ~(uint64)0 - page - address) {
      return FALSE;
    }

    taken = address + memory_size + (page - 1U);
    taken -= taken % page;
  }

  return TRUE;
}

/*
The cursor is a byte offset into the dynamic table.
*/
NexusError *p_dynamic_library_platform_dependency_next(PDynamicLibraryPlatformData *platform_data, uint64 *cursor, const char **out_name) {
  NexusByteReader *reader;
  const byte      *string_table = NULL;
  const byte      *mapped_dynamic;
  uint64           mapped_dynamic_size;
  uint64           string_table_size;
  uint64           dynamic_address = 0;
  uint64           string_address  = 0;
  uint64           string_size     = 0;
  uint64           entry_offset    = 0;
  int64            tag             = DT_NULL;
  uint64           value           = 0;
  uint64           name_offset;
  uint64           name_end;
  uint32           dynamic_count     = 0;
  uint32           string_count      = 0;
  uint32           string_size_count = 0;
  uint64           dependency_offset = 0;
  uint64           dependency_cursor = 0;
  boolean          dependency_found  = FALSE;
  uint16           i;

  NEXUS_PROGRAM_PRECONDITION(platform_data != NULL, "platform_data must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(cursor != NULL, "cursor must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_name != NULL, "out_name must not be NULL");

  *out_name = NULL;
  reader    = &platform_data->reader;

  /* --- DYNAMIC TABLE LOCATION --- */

  /* Initialization read the table of the first PT_DYNAMIC at its file offset.
     The native loader takes the last one, at its virtual address. Both must be
     the same table, or the names found here are not the names it loads. */
  for (i = 0; i < platform_data->program_entry_count; i++) {
    const byte *header = &platform_data->mapped_data[platform_data->program_offset + ((uint64)platform_data->program_entry_size * i)];

    if (nexus_bits_reader_uint32_read(reader, header) != PT_DYNAMIC) {
      continue;
    }

#  if NEXUS_ARCHITECTURE_BITS_NATIVE == 32
    dynamic_address = nexus_bits_reader_uint32_read(reader, header + 0x08);
#  else
    dynamic_address = nexus_bits_reader_uint64_read(reader, header + 0x10);
#  endif
    dynamic_count++;
  }

  if (!p_dynamic_library_platform_segments_separate(platform_data) || dynamic_count != 1U ||
      !p_dynamic_library_platform_address_resolve(platform_data, dynamic_address, &mapped_dynamic, &mapped_dynamic_size) ||
      mapped_dynamic != platform_data->mapped_data + platform_data->dynamic_offset) {
    goto invalid;
  }

  /* --- DYNAMIC TABLE --- */

  /* Initialization already found the terminator, so the walk ends at it. */
  for (;;) {
    if (!p_dynamic_library_platform_dynamic_entry_next(reader, &platform_data->mapped_data[platform_data->dynamic_offset],
                                                       platform_data->dynamic_size, &entry_offset, &tag, &value)) {
      break;
    }

    if (tag == DT_NULL) {
      break;
    }

    if (tag == DT_STRTAB) {
      string_address = value;
      string_count++;
    } else if (tag == DT_STRSZ) {
      string_size = value;
      string_size_count++;
    } else if ((tag == DT_NEEDED || tag == DT_FILTER || tag == DT_AUXILIARY) && !dependency_found && entry_offset > *cursor) {
      dependency_offset = value;
      dependency_cursor = entry_offset;
      dependency_found  = TRUE;
    }
  }

  if (!dependency_found) {
    return NEXUS_PROGRAM_ERROR_SUCCESS();
  }

  /* --- NAME --- */

  if (string_count != 1U || string_size_count != 1U ||
      !p_dynamic_library_platform_address_resolve(platform_data, string_address, &string_table, &string_table_size) ||
      string_size > string_table_size) {
    goto invalid;
  }

  name_offset = dependency_offset;

  for (name_end = name_offset; name_end < string_size; name_end++) {
    if (string_table[name_end] == '\0') {
      break;
    }
  }

  if (name_end >= string_size) {
    goto invalid;
  }

  *out_name = (const char *)(string_table + name_offset);
  *cursor   = dependency_cursor;

  return NEXUS_PROGRAM_ERROR_SUCCESS();

invalid:
  return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY, "Invalid or ambiguous ELF dependency metadata in library '%s'.",
                                     platform_data->library_path->buffer);
}

/* --- RAW SYMBOL INSPECTION --- */
NexusError *p_dynamic_library_platform_symbol_inspect(PDynamicLibraryPlatformData *platform_data, const char *symbol, const void **out_data,
                                                      uint_large *out_size) {
  NexusByteReader     *reader;
  const byte          *symbol_table;
  const byte          *string_table;
  const byte          *hash_table;
  uint64               symbol_address    = 0;
  uint64               string_address    = 0;
  uint64               sysv_hash_address = 0;
  uint64               gnu_hash_address  = 0;
  uint64               symbol_entry_size = 0;
  uint64               string_size       = 0;
  uint64               symbol_table_size;
  uint64               string_table_size;
  uint64               hash_table_size;
  boolean              symbol_found            = FALSE;
  boolean              string_found            = FALSE;
  boolean              sysv_hash_found         = FALSE;
  boolean              gnu_hash_found          = FALSE;
  boolean              symbol_entry_size_found = FALSE;
  boolean              string_size_found       = FALSE;
  uint64               cursor;
  int64                tag;
  uint64               value;
  uint64               symbol_limit;
  uint64               symbol_index;
  uint64               chain_offset;
  uint64               chain_limit;
  uint64               step;
  uint32               bucket_count;
  uint32               hash;
  const byte          *chain_table;
  const byte          *result      = NULL;
  uint64               result_size = 0;
  boolean              name_found  = FALSE;
  boolean              gnu_hash;
  boolean              dynamic_terminated = FALSE;
  const unsigned char *character;

  NEXUS_PROGRAM_PRECONDITION(platform_data != NULL, "platform_data must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(symbol != NULL, "symbol must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_data != NULL, "out_data must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(out_size != NULL, "out_size must not be NULL");

  *out_data = NULL;
  *out_size = 0;

  reader = &platform_data->reader;

  /* --- DYNAMIC TABLE --- */
  cursor = 0;

  for (;;) {
    if (!p_dynamic_library_platform_dynamic_entry_next(reader, &platform_data->mapped_data[platform_data->dynamic_offset],
                                                       platform_data->dynamic_size, &cursor, &tag, &value)) {
      break;
    }

    if (tag == DT_NULL) {
      dynamic_terminated = TRUE;
      break;
    }

    switch (tag) {
    case DT_SYMTAB:
      if (symbol_found) {
        goto invalid;
      }

      symbol_address = value;
      symbol_found   = TRUE;
      break;
    case DT_STRTAB:
      if (string_found) {
        goto invalid;
      }

      string_address = value;
      string_found   = TRUE;
      break;
    case DT_SYMENT:
      if (symbol_entry_size_found) {
        goto invalid;
      }

      symbol_entry_size       = value;
      symbol_entry_size_found = TRUE;
      break;
    case DT_STRSZ:
      if (string_size_found) {
        goto invalid;
      }

      string_size       = value;
      string_size_found = TRUE;
      break;
    case DT_HASH:
      if (sysv_hash_found) {
        goto invalid;
      }

      sysv_hash_address = value;
      sysv_hash_found   = TRUE;
      break;
    case DT_GNU_HASH:
      if (gnu_hash_found) {
        goto invalid;
      }

      gnu_hash_address = value;
      gnu_hash_found   = TRUE;
      break;
    default:
      break;
    }
  }

#  if NEXUS_ARCHITECTURE_BITS_NATIVE == 32
  if (symbol_entry_size != 16) {
    goto invalid;
  }
#  else
  if (symbol_entry_size != 24) {
    goto invalid;
  }
#  endif
  if (!dynamic_terminated || !symbol_found || !string_found || !string_size_found || string_size == 0 || (!sysv_hash_found && !gnu_hash_found)) {
    goto invalid;
  }

  if (!p_dynamic_library_platform_address_resolve(platform_data, symbol_address, &symbol_table, &symbol_table_size) ||
      !p_dynamic_library_platform_address_resolve(platform_data, string_address, &string_table, &string_table_size) ||
      string_size > string_table_size) {
    goto invalid;
  }

  symbol_limit = symbol_table_size / symbol_entry_size;

  if (symbol_limit == 0) {
    goto invalid;
  }

  /* --- HASH TABLE --- */
  /* GNU hash is preferred when both exist, as in the native loader. The
   * Bloom filter is not needed for correctness of a direct bucket search. */
  gnu_hash = gnu_hash_found;

  if (!p_dynamic_library_platform_address_resolve(platform_data, gnu_hash ? gnu_hash_address : sysv_hash_address, &hash_table, &hash_table_size)) {
    goto invalid;
  }

  if (gnu_hash) {
    uint32 bloom_count;
    uint32 symbol_base;
    uint64 bucket_offset;

    if (hash_table_size < 16) {
      goto invalid;
    }

    bucket_count = nexus_bits_reader_uint32_read(reader, hash_table);
    symbol_base  = nexus_bits_reader_uint32_read(reader, hash_table + 4);
    bloom_count  = nexus_bits_reader_uint32_read(reader, hash_table + 8);

    if (bucket_count == 0 || bloom_count == 0 || symbol_base == 0 || symbol_base > symbol_limit) {
      goto invalid;
    }

    /* The Bloom words are native ELF class width; buckets/chains are uint32. */
    bucket_offset = 16 + ((uint64)bloom_count * (NEXUS_ARCHITECTURE_BITS_NATIVE / 8));

    if (bucket_offset > hash_table_size || (uint64)bucket_count * 4 > hash_table_size - bucket_offset) {
      goto invalid;
    }

    chain_offset = bucket_offset + ((uint64)bucket_count * 4);
    chain_table  = hash_table + chain_offset;
    chain_limit  = (hash_table_size - chain_offset) / 4;

    hash = 5381U;

    for (character = (const unsigned char *)symbol; *character != 0; character++) {
      hash = (hash * 33U) + *character;
    }

    symbol_index = nexus_bits_reader_uint32_read(reader, hash_table + bucket_offset + ((uint64)(hash % bucket_count) * 4));

    if (symbol_index != 0 && symbol_index < symbol_base) {
      goto invalid;
    }
    /* In GNU hash the chains are indexed relative to the first hashed symbol. */
    chain_offset = symbol_base;
  } else {
    uint32 chain_count;
    uint64 bucket_bytes;

    if (hash_table_size < 8) {
      goto invalid;
    }

    bucket_count = nexus_bits_reader_uint32_read(reader, hash_table);
    chain_count  = nexus_bits_reader_uint32_read(reader, hash_table + 4);
    bucket_bytes = (uint64)bucket_count * 4;

    if (bucket_count == 0 || chain_count == 0 || chain_count > symbol_limit || bucket_bytes > hash_table_size - 8 ||
        (uint64)chain_count * 4 > hash_table_size - 8 - bucket_bytes) {
      goto invalid;
    }

    chain_table  = hash_table + 8 + bucket_bytes;
    chain_limit  = chain_count;
    symbol_limit = chain_count;
    chain_offset = 0;

    hash = 0;

    for (character = (const unsigned char *)symbol; *character != 0; character++) {
      uint32 high;

      hash = (hash << 4) + *character;
      high = hash & 0xF0000000U;
      hash ^= high >> 24;
      hash &= ~high;
    }

    symbol_index = nexus_bits_reader_uint32_read(reader, hash_table + 8 + ((uint64)(hash % bucket_count) * 4));
  }

  /* --- SYMBOL LOOKUP --- */
  /* A SysV chain is a linked list and can be cyclic in a malformed file.
   * A GNU chain advances monotonically. Both are bounded by mapped storage. */
  for (step = 0; symbol_index != STN_UNDEF; step++) {
    const byte *entry;
    uint32      chain_value;
    uint32      name_offset;
    uint64      chain_index;

    if (step >= chain_limit || symbol_index >= symbol_limit || symbol_index < chain_offset) {
      goto invalid;
    }

    chain_index = symbol_index - chain_offset;

    if (chain_index >= chain_limit) {
      goto invalid;
    }

    chain_value = nexus_bits_reader_uint32_read(reader, chain_table + (chain_index * 4));
    entry       = symbol_table + (symbol_index * symbol_entry_size);
    name_offset = nexus_bits_reader_uint32_read(reader, entry);

    if (!gnu_hash || (chain_value | 1U) == (hash | 1U)) {
      const char *name;
      uint64      name_capacity;
      uint64      name_length;

      if (name_offset >= string_size) {
        goto invalid;
      }

      name          = (const char *)(string_table + name_offset);
      name_capacity = string_size - name_offset;

      /* Establish termination within the string table before using Nexus's
       * nul-terminated string comparison on file-backed data. */
      for (name_length = 0; name_length < name_capacity; name_length++) {
        if (name[name_length] == '\0') {
          break;
        }
      }

      if (name_length == name_capacity) {
        goto invalid;
      }

      if (nexus_strings_string_equals(name, symbol)) {
        uint8  info;
        uint8  other;
        uint16 section;
        uint64 address;
        uint64 size;
        uint64 available;
        uint8  binding;
        uint8  visibility;

#  if NEXUS_ARCHITECTURE_BITS_NATIVE == 32
        address = nexus_bits_reader_uint32_read(reader, entry + 0x04);
        size    = nexus_bits_reader_uint32_read(reader, entry + 0x08);
        info    = entry[0x0C];
        other   = entry[0x0D];
        section = nexus_bits_reader_uint16_read(reader, entry + 0x0E);
#  else
        info    = entry[0x04];
        other   = entry[0x05];
        section = nexus_bits_reader_uint16_read(reader, entry + 0x06);
        address = nexus_bits_reader_uint64_read(reader, entry + 0x08);
        size    = nexus_bits_reader_uint64_read(reader, entry + 0x10);
#  endif
        binding    = ELF32_ST_BIND(info);
        visibility = ELF32_ST_VISIBILITY(other);

        /* Ignore imports and non-exported entries. Reject ambiguity rather
         * than silently choosing one of several versioned definitions. */
        if (section != SHN_UNDEF && (binding == STB_GLOBAL || binding == STB_WEAK) && (visibility == STV_DEFAULT || visibility == STV_PROTECTED)) {
          if (name_found) {
            goto invalid;
          }

          name_found = TRUE;

          if (ELF32_ST_TYPE(info) == STT_OBJECT && section < SHN_LORESERVE && size != 0) {
            if (!p_dynamic_library_platform_address_resolve(platform_data, address, &result, &available) || size > available) {
              goto invalid;
            }

            result_size = size;
          }
        }
      }
    }

    if (gnu_hash) {
      if ((chain_value & 1U) != 0) {
        break;
      }

      symbol_index++;
    } else {
      symbol_index = chain_value;
    }
  }

  if (result == NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_SYMBOL_FAILURE, "No inspectable file-backed data symbol '%s' in library '%s'.", symbol,
                                       platform_data->library_path->buffer);
  }

  *out_data = result;
  *out_size = (uint_large)result_size;

  return NEXUS_PROGRAM_ERROR_SUCCESS();

invalid:
  return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_SYMBOL_FAILURE, "Invalid or ambiguous ELF symbol metadata for '%s' in library '%s'.",
                                     symbol, platform_data->library_path->buffer);
}

#endif
