/* The sizes, alignments and member offsets and sizes of the binlog-compatible
 * C header's object structures, checked in C (C99) against the measured
 * layouts written out by hand in layout_expected_*.h (docs/format-notes.md
 * section 17). Exits non-zero, naming the structure and member, on the first
 * mismatch. Like a program written for the reference library, it does not
 * define NOMINMAX or WIN32_LEAN_AND_MEAN, and it spells every member of every
 * structure in the tables.
 *
 * C99 has no alignof: a structure's alignment is the offset of a member of
 * that type after a char, in a holder structure declared at file scope for
 * each table entry (a type defined inside offsetof is not portable C). */
#if defined(NOMINMAX) || defined(WIN32_LEAN_AND_MEAN)
#error "the layout test must compile as a binlog user does"
#endif

#include <blfx/binlog_compat.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* A number the tables give per target: the 64-bit one (Windows x64 and
 * Linux x86-64) or the 32-bit Windows one (docs/format-notes.md section
 * 20). */
#if defined(_WIN32) && !defined(_WIN64)
#define BLFX_LAYOUT_W32(n64, n32) (n32)
#else
#define BLFX_LAYOUT_W32(n64, n32) (n64)
#endif

/* First pass: one alignment holder per structure. Its member is declared
 * through the structure tag <type>_t, which a misspelled tag would leave
 * incomplete, so the tag is spelled and checked too. */
#define BLFX_LAYOUT_STRUCT(type, size, alignment, rows) \
  struct blfx_layout_align_##type {                    \
    char c;                                            \
    struct type##_t t;                                 \
  };
#define BLFX_LAYOUT_MEMBER(type, member, offset, size, member_type)
#define BLFX_LAYOUT_NESTED(type, member, offset, size)
#define BLFX_LAYOUT_SAME_TYPE(name, type)
#include "layout_expected_can_general.h"
#include "layout_expected_eth_fr.h"
#include "layout_expected_lin.h"
#include "layout_expected_most_tpdiag.h"
#undef BLFX_LAYOUT_STRUCT
#undef BLFX_LAYOUT_MEMBER
#undef BLFX_LAYOUT_NESTED
#undef BLFX_LAYOUT_SAME_TYPE

static int blfx_layout_check(const char* type, const char* member, const char* what, size_t got,
                             size_t expected) {
  if (got != expected) {
    printf("%s%s%s: %s is %lu, expected %lu\n", type, member[0] != '\0' ? "." : "", member, what,
           (unsigned long)got, (unsigned long)expected);
    return 1;
  }
  return 0;
}

/* Second pass: every row checked; the first failure ends the run. */
#define BLFX_LAYOUT_STRUCT(type, size, alignment, rows)                                   \
  if (blfx_layout_check(#type, "", "size", sizeof(type), (size)) != 0 ||                 \
      blfx_layout_check(#type, "", "alignment", offsetof(struct blfx_layout_align_##type, t), \
                        (alignment)) != 0) {                                              \
    return 1;                                                                             \
  }                                                                                       \
  rows
#define BLFX_LAYOUT_NESTED(type, member, offset, size)                                        \
  if (blfx_layout_check(#type, #member, "offset", offsetof(type, member), (offset)) != 0 ||  \
      blfx_layout_check(#type, #member, "size", sizeof(((type*)0)->member), (size)) != 0) {  \
    return 1;                                                                                \
  }
#define BLFX_LAYOUT_MEMBER(type, member, offset, size, member_type) \
  BLFX_LAYOUT_NESTED(type, member, offset, size)
/* A typedef name that names another structure's type itself: one object
 * declared twice, once with each, is valid only if the two types are
 * compatible, which two distinct structure types never are (C99 6.7p4, a
 * constraint the compiler must diagnose; GCC, Clang and MSVC refuse it as an
 * error whatever the warning options). The object appears only under
 * sizeof, which does not evaluate it, so nothing needs to define it. */
#define BLFX_LAYOUT_SAME_TYPE(name, type)                                 \
  {                                                                       \
    extern name blfx_layout_same_##name;                                  \
    extern type blfx_layout_same_##name;                                  \
    if (blfx_layout_check(#name, "", "size",                              \
                          sizeof(blfx_layout_same_##name), sizeof(type)) != 0) { \
      return 1;                                                           \
    }                                                                     \
  }

/* The statistics structure's 72 bytes from +64 under both spellings, binlog
 * 5.5.6's mReserved[18] and binlog 5.9.2's members (docs/format-notes.md
 * section 17), and an initializer of {0} zeroing all of them. */
static int blfx_statistics_ex_check(void) {
  static const unsigned char zero[72] = {0};
  unsigned char bytes[sizeof(VBLFileStatisticsEx)];
  VBLFileStatisticsEx initialized = {0};
  if (blfx_layout_check("VBLFileStatisticsEx", "", "size", sizeof(VBLFileStatisticsEx), 136) != 0 ||
      blfx_layout_check("VBLFileStatisticsEx", "mReserved", "offset", offsetof(VBLFileStatisticsEx, mReserved), 64) != 0 ||
      blfx_layout_check("VBLFileStatisticsEx", "mReserved", "size", sizeof initialized.mReserved, 72) != 0 ||
      blfx_layout_check("VBLFileStatisticsEx", "mMeasurementStartTimeNs", "offset",
                        offsetof(VBLFileStatisticsEx, mMeasurementStartTimeNs), 64) != 0 ||
      blfx_layout_check("VBLFileStatisticsEx", "mMeasurementStartTimeNs", "size",
                        sizeof initialized.mMeasurementStartTimeNs, 4) != 0 ||
      blfx_layout_check("VBLFileStatisticsEx", "mTimezoneInfoValid", "offset",
                        offsetof(VBLFileStatisticsEx, mTimezoneInfoValid), 68) != 0 ||
      blfx_layout_check("VBLFileStatisticsEx", "mIsDST", "offset", offsetof(VBLFileStatisticsEx, mIsDST), 69) != 0 ||
      blfx_layout_check("VBLFileStatisticsEx", "mUTCOffset", "offset", offsetof(VBLFileStatisticsEx, mUTCOffset), 70) != 0 ||
      blfx_layout_check("VBLFileStatisticsEx", "mUTCOffset", "size", sizeof initialized.mUTCOffset, 2) != 0 ||
      blfx_layout_check("VBLFileStatisticsEx", "mLastObjectTimeNs", "offset",
                        offsetof(VBLFileStatisticsEx, mLastObjectTimeNs), 72) != 0 ||
      blfx_layout_check("VBLFileStatisticsEx", "blfx_reserved_tail", "offset",
                        offsetof(VBLFileStatisticsEx, blfx_reserved_tail), 76) != 0 ||
      blfx_layout_check("VBLFileStatisticsEx", "blfx_reserved_tail", "size", sizeof initialized.blfx_reserved_tail,
                        60) != 0) {
    return 1;
  }
  memcpy(bytes, &initialized, sizeof bytes);
  if (memcmp(bytes + 64, zero, sizeof zero) != 0) {
    puts("VBLFileStatisticsEx: {0} left a byte from +64 not zero");
    return 1;
  }
  {
    /* A positional initializer written for binlog 5.5.6's interface: the
     * union's first member is mReserved[18], so the 18 values fill it in
     * order. */
    VBLFileStatisticsEx positional = {136, 1, 2, 3, 4, 5, 6, 7, 8, {0}, {0},
                                      {{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18}}};
    if (positional.mReserved[0] != 1 || positional.mReserved[17] != 18 || positional.mObjectsRead != 8) {
      puts("VBLFileStatisticsEx: a 5.5.6 positional initializer does not fill mReserved");
      return 1;
    }
  }
  /* A value written through one spelling is read through the other. */
  initialized.mUTCOffset = -60;
  if (((const unsigned char*)initialized.mReserved)[6] != 0xC4 ||
      ((const unsigned char*)initialized.mReserved)[7] != 0xFF) {
    puts("VBLFileStatisticsEx: mUTCOffset is not bytes 6 and 7 of mReserved");
    return 1;
  }
  return 0;
}

int main(void) {
#include "layout_expected_can_general.h"
#include "layout_expected_eth_fr.h"
#include "layout_expected_lin.h"
#include "layout_expected_most_tpdiag.h"
  if (blfx_statistics_ex_check() != 0) {
    return 1;
  }
  puts("every C layout as measured");
  return 0;
}
