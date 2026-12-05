/* The CAN FD 64 extension-block macros of the binlog-compatible C header,
 * run through their C expansions (C99). Their results read the object, so
 * they are not constant expressions and source_compat.c cannot check their
 * values at compile time; this program does, with the vectors of
 * macro_results_test.cpp, and exits non-zero on the first wrong result.
 * The macros evaluate their argument more than once, as the header says;
 * every argument here is a plain address. */
#include <blfx/binlog_compat.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* The two members the macros read, under the same names and paths. */
struct ext_frame_holder {
  VBLObjectHeader mHeader;
  uint8_t mExtDataOffset;
};

static struct ext_frame_holder holder(uint8_t offset, uint32_t object_size) {
  struct ext_frame_holder h;
  memset(&h, 0, sizeof(h));
  h.mHeader.mBase.mObjectSize = object_size;
  h.mExtDataOffset = offset;
  return h;
}

static int has_ext(uint8_t offset, uint32_t object_size, int expected) {
  struct ext_frame_holder h = holder(offset, object_size);
  const struct ext_frame_holder c = holder(offset, object_size);
  int got = BLHasExtFrameData(&h);
  int got_const = BLHasExtFrameData(&c);
  if (got != expected || got_const != expected) {
    printf("BLHasExtFrameData(offset %u, size %lu) gave %d and %d, expected %d\n", (unsigned)offset,
           (unsigned long)object_size, got, got_const, expected);
    return 1;
  }
  return 0;
}

static int ext_ptr(uint8_t offset) {
  struct ext_frame_holder h = holder(offset, 0);
  const struct ext_frame_holder c = holder(offset, 0);
  VBLCANFDExtFrameData* p = BLExtFrameDataPtr(&h);
  VBLCANFDExtFrameData* pc = BLExtFrameDataPtr(&c);
  if ((uintptr_t)p != (uintptr_t)&h + (uintptr_t)offset || (uintptr_t)pc != (uintptr_t)&c + (uintptr_t)offset) {
    printf("BLExtFrameDataPtr(offset %u) is not the address plus the offset\n", (unsigned)offset);
    return 1;
  }
  return 0;
}

int main(void) {
  int failures = 0;
  failures += has_ext(76, 80, 0);
  failures += has_ext(76, 84, 1);
  failures += has_ext(136, 144, 1);
  failures += has_ext(136, 88, 0);
  failures += has_ext(144, 152, 1);
  failures += has_ext(0, 0, 0);
  failures += has_ext(0, 144, 0);
  failures += has_ext(0, 0xFFFFFFFFu, 0);
  /* The largest offset against the largest size: computed without overflow. */
  failures += has_ext(255, 0xFFFFFFFFu, 1);
  failures += has_ext(255, 262, 0);
  failures += has_ext(255, 263, 1);
  failures += ext_ptr(0);
  failures += ext_ptr(76);
  failures += ext_ptr(136);
  failures += ext_ptr(255);
  if (failures != 0) {
    printf("%d failure(s)\n", failures);
    return 1;
  }
  puts("all C macro results as expected");
  return 0;
}
