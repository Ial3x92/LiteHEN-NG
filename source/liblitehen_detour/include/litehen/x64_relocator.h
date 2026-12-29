/* Copyright (C) 2026 LiteHEN
 *
 * Allocation-free x86-64 trampoline relocator. The caller owns the output
 * buffer and supplies the virtual source/destination execution addresses.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum litehen_x64_relocate_error {
  LITEHEN_X64_RELOCATE_OK = 0,
  LITEHEN_X64_RELOCATE_INVALID_ARGUMENT,
  LITEHEN_X64_RELOCATE_DECODE_ERROR,
  LITEHEN_X64_RELOCATE_TOO_MANY_INSTRUCTIONS,
  LITEHEN_X64_RELOCATE_OUTPUT_TOO_SMALL,
  LITEHEN_X64_RELOCATE_UNSUPPORTED_RELATIVE,
  LITEHEN_X64_RELOCATE_INTERNAL_TARGET_NOT_BOUNDARY,
  LITEHEN_X64_RELOCATE_RIP_DISPLACEMENT_OUT_OF_RANGE,
};

struct litehen_x64_relocate_result {
  size_t source_size;
  size_t trampoline_size;
  size_t error_offset;
  enum litehen_x64_relocate_error error;
};

/* Worst-case output when stealing the first 14 bytes of a function. */
#define LITEHEN_X64_TRAMPOLINE_CAPACITY 256u

/* Relocate whole instructions and append an absolute jump back to source. */
bool litehen_x64_relocate(const uint8_t *source, uintptr_t source_address,
                        uint8_t *destination, uintptr_t destination_address,
                        size_t min_source_size, size_t destination_capacity,
                        struct litehen_x64_relocate_result *result);

const char *litehen_x64_relocate_error_string(
    enum litehen_x64_relocate_error error);

#ifdef __cplusplus
}
#endif
