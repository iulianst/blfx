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
#include "layout_expected_can_general.h"
#undef BLFX_LAYOUT_STRUCT
#undef BLFX_LAYOUT_MEMBER
#undef BLFX_LAYOUT_NESTED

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

int main(void) {
#include "layout_expected_can_general.h"
  puts("every C layout as measured");
  return 0;
}
