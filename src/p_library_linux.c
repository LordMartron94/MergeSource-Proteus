#include <dlfcn.h>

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

struct PLibraryPlatformData {
  const NexusPath *library_path;

  NexusByteReader reader;

  void *dl_file;
};

/* manual/reference: https://refspecs.linuxfoundation.org/elf/elf.pdf */

NexusError *p_dynamic_library_platform_initialize(const NexusPath *library_path, const byte *mapped_data, uint_large mapped_data_size,
                                                  PLibraryPlatformData **out_platform_data) {
  ProteusBitsKind bits_kind;
  NexusByteReader reader;

  PLibraryPlatformData *platform_data;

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
    uint64 file_offset;
    uint16 entry_size;
    uint16 entry_count;

    uint16 i;

    boolean dynamic_found;
    uint64  dynamic_offset;
    uint64  dynamic_size;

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

      cursor     = 0;
      null_found = FALSE;

      for (;;) {
        int64  dynamic_tag;
        uint64 dynamic_value;

        if (bits_kind == PBK_32_BITS) {
          if ((dynamic_size - cursor) < 8) {
            break;
          }

          dynamic_tag   = nexus_bits_reader_int32_read(&reader, &mapped_data[dynamic_offset + cursor + 0x00]);
          dynamic_value = nexus_bits_reader_uint32_read(&reader, &mapped_data[dynamic_offset + cursor + 0x04]);

          cursor += 8;
        } else {
          if ((dynamic_size - cursor) < 16) {
            break;
          }

          dynamic_tag   = nexus_bits_reader_int64_read(&reader, &mapped_data[dynamic_offset + cursor + 0x00]);
          dynamic_value = nexus_bits_reader_uint64_read(&reader, &mapped_data[dynamic_offset + cursor + 0x08]);

          cursor += 16;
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
  platform_data               = (PLibraryPlatformData *)nexus_memory_allocate(NEXUS_SIZEOF(*platform_data));
  platform_data->reader       = reader;
  platform_data->library_path = library_path;
  platform_data->dl_file      = NULL;
  *out_platform_data          = platform_data;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

void p_dynamic_library_platform_deinitialize(PLibraryPlatformData *platform_data) {
  NEXUS_PROGRAM_PRECONDITION(platform_data != NULL, "mapped_data must not be NULL");

  nexus_memory_deallocate(platform_data);
}

NexusError *p_dynamic_library_platform_load(PLibraryPlatformData *platform_data) {
  NEXUS_PROGRAM_PRECONDITION(platform_data != NULL, "mapped_data must not be NULL");

  platform_data->dl_file = dlopen(platform_data->library_path->buffer, RTLD_NOW | RTLD_LOCAL);
  if (platform_data->dl_file == NULL) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "failure loading library '%s': %s", platform_data->library_path->buffer,
                                       dlerror());
  }

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

NexusError *p_dynamic_library_platform_unload(PLibraryPlatformData *platform_data) {
  NEXUS_PROGRAM_PRECONDITION(platform_data != NULL, "mapped_data must not be NULL");

  if (dlclose(platform_data->dl_file) != 0) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_UNLOAD_FAILURE, "failure unloading library '%s': %s",
                                       platform_data->library_path->buffer, dlerror());
  }
  platform_data->dl_file = NULL;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

#endif