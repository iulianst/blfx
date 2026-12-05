/* The CAN FD 64 extension-block macros of the binlog-compatible C header,
 * run through their C expansions (C99) on the two structures they serve,
 * VBLCANFDMessage64 and VBLCANFDErrorFrame64 (CAN_and_General sections 3.4
 * and 3.7). Their results read the object, so they are not constant
 * expressions and source_compat.c cannot check their values at compile time;
 * this program does, with the vectors of macro_results_test.cpp, and exits
 * non-zero on the first wrong result. The macros evaluate their argument
 * more than once, as the header says; every argument here is a plain
 * address.
 *
 * BLExtFrameDataPtr's result is used through a member access, which compiles
 * only on a pointer to the extension block structure (a void* or a byte
 * pointer would not), so building this program pins the C result type. */
#include <blfx/binlog_compat.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static VBLCANFDMessage64 message64(uint8_t offset, uint32_t object_size) {
  VBLCANFDMessage64 m;
  memset(&m, 0, sizeof(m));
  m.mHeader.mBase.mObjectSize = object_size;
  m.mExtDataOffset = offset;
  return m;
}

static VBLCANFDErrorFrame64 error_frame64(uint8_t offset, uint32_t object_size) {
  VBLCANFDErrorFrame64 e;
  memset(&e, 0, sizeof(e));
  e.mHeader.mBase.mObjectSize = object_size;
  e.mExtDataOffset = offset;
  return e;
}

static int has_ext(uint8_t offset, uint32_t object_size, int expected) {
  VBLCANFDMessage64 m = message64(offset, object_size);
  const VBLCANFDMessage64 mc = message64(offset, object_size);
  VBLCANFDErrorFrame64 e = error_frame64(offset, object_size);
  const VBLCANFDErrorFrame64 ec = error_frame64(offset, object_size);
  int got_m = BLHasExtFrameData(&m);
  int got_mc = BLHasExtFrameData(&mc);
  int got_e = BLHasExtFrameData(&e);
  int got_ec = BLHasExtFrameData(&ec);
  if (got_m != expected || got_mc != expected || got_e != expected || got_ec != expected) {
    printf("BLHasExtFrameData(offset %u, size %lu) gave %d, %d, %d and %d, expected %d\n", (unsigned)offset,
           (unsigned long)object_size, got_m, got_mc, got_e, got_ec, expected);
    return 1;
  }
  return 0;
}

static int ext_ptr(uint8_t offset) {
  VBLCANFDMessage64 m = message64(offset, 0);
  const VBLCANFDMessage64 mc = message64(offset, 0);
  VBLCANFDErrorFrame64 e = error_frame64(offset, 0);
  const VBLCANFDErrorFrame64 ec = error_frame64(offset, 0);
  VBLCANFDExtFrameData* p = BLExtFrameDataPtr(&m);
  VBLCANFDExtFrameData* pc = BLExtFrameDataPtr(&mc);
  VBLCANFDExtFrameData* q = BLExtFrameDataPtr(&e);
  VBLCANFDExtFrameData* qc = BLExtFrameDataPtr(&ec);
  if ((uintptr_t)p != (uintptr_t)&m + (uintptr_t)offset || (uintptr_t)pc != (uintptr_t)&mc + (uintptr_t)offset ||
      (uintptr_t)q != (uintptr_t)&e + (uintptr_t)offset || (uintptr_t)qc != (uintptr_t)&ec + (uintptr_t)offset) {
    printf("BLExtFrameDataPtr(offset %u) is not the address plus the offset\n", (unsigned)offset);
    return 1;
  }
  return 0;
}

/* At the structure's own extension block (136 in type 101, 140 in type
 * 104), the macro's result reads that block's members. */
static int ext_members(void) {
  VBLCANFDMessage64 m = message64(136, 144);
  VBLCANFDErrorFrame64 e = error_frame64(140, 152);
  m.mExtFrameData.mBTRExtArb = 0x11223344u;
  m.mExtFrameData.mBTRExtData = 0x55667788u;
  e.mExtFrameData.mBTRExtArb = 0x99AABBCCu;
  e.mExtFrameData.mBTRExtData = 0xDDEEFF00u;
  if (BLExtFrameDataPtr(&m) != &m.mExtFrameData || BLExtFrameDataPtr(&e) != &e.mExtFrameData) {
    puts("BLExtFrameDataPtr does not point at the structure's extension block");
    return 1;
  }
  if (BLExtFrameDataPtr(&m)->mBTRExtArb != 0x11223344u || BLExtFrameDataPtr(&m)->mBTRExtData != 0x55667788u ||
      BLExtFrameDataPtr(&e)->mBTRExtArb != 0x99AABBCCu || BLExtFrameDataPtr(&e)->mBTRExtData != 0xDDEEFF00u) {
    puts("BLExtFrameDataPtr's members do not read the extension block");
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
  failures += ext_members();
  if (failures != 0) {
    printf("%d failure(s)\n", failures);
    return 1;
  }
  puts("all C macro results as expected");
  return 0;
}
