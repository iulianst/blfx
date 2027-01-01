// Peeking, skipping and reading objects through the C interface
// (docs/format-notes.md §18). A peek announces the next object and writes
// its 16-byte base header; a read or a skip consumes it. The reference
// library crashed on several call orders (a read without a peek, a zeroed
// header, a buffer size of 1) and left its stream unusable on others (a
// zeroed header to a skip, the read without a size); blfx refuses each with
// 0 and keeps the stream usable. A skip without a peek skips exactly one
// object and ignores the caller's header. The sized read's shared cases
// (buffers of an exact size, allocations) are in secure_read_cases.inc,
// compiled here and into the allocation tests.
#include "cabi_files.hpp"
#include "read_files.hpp"
#include "tail_file.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "secure_read_cases.inc"

namespace {

using blfx::test::can_at;
using blfx::test::expect_next_is;
using blfx::test::filled_base;
using blfx::test::guarded_buffer;
using blfx::test::read_handle;
using blfx::test::scratch_dir;

constexpr std::uint32_t id_b = 0x222;
constexpr std::uint32_t id_c = 0x444;

std::vector<std::vector<std::byte>> abc() {
  return {can_at(1000000, blfx::test::id_a), can_at(2000000, id_b, 2), can_at(3000000, id_c, 3)};
}

bool same_bytes(const void* a, const void* b, std::size_t n) { return std::memcmp(a, b, n) == 0; }

// A peek writes the 16 bytes of the base header and nothing after them;
// into a buffer of exactly 16 bytes too.
TEST(CabiPeek, WritesTheBaseHeaderOnly) {
  scratch_dir dir;
  const auto objects = abc();
  read_handle h(dir, objects, "peek.blf");
  guarded_buffer b(16, 16);
  ASSERT_EQ(BLPeekObject(h.get(), b.object()), 1);
  EXPECT_TRUE(same_bytes(b.data(), objects[0].data(), 16));
  EXPECT_TRUE(b.guard_intact());
  const VBLObjectHeaderBase* base = b.object();
  EXPECT_EQ(base->mSignature, BL_OBJ_SIGNATURE);
  EXPECT_EQ(base->mHeaderSize, 32u);
  EXPECT_EQ(base->mHeaderVersion, 1u);
  EXPECT_EQ(base->mObjectSize, 56u);
  EXPECT_EQ(base->mObjectType, 86u);

  // Exactly 16 bytes, no guard: nothing is written past them.
  read_handle h2(dir, objects, "peek16.blf");
  guarded_buffer exact(16, 0);
  ASSERT_EQ(BLPeekObject(h2.get(), exact.object()), 1);
  EXPECT_TRUE(same_bytes(exact.data(), objects[0].data(), 16));
}

// A second peek before a read or skip fails and writes nothing; the first
// object is still the one read.
TEST(CabiPeek, SecondPeekFails) {
  scratch_dir dir;
  read_handle h(dir, abc(), "double.blf");
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  VBLObjectHeaderBase second = filled_base();
  EXPECT_EQ(BLPeekObject(h.get(), &second), 0);
  const VBLObjectHeaderBase canary = filled_base();
  EXPECT_TRUE(same_bytes(&second, &canary, sizeof canary));
  guarded_buffer b(56);
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 56), 1);
  std::uint32_t id = 0;
  std::memcpy(&id, b.data() + 36, sizeof id);
  EXPECT_EQ(id, blfx::test::id_a);
  expect_next_is(h.get(), id_b);
}

// At the end a peek fails and writes nothing; so does every call with a
// null header, a write handle or a handle that names nothing.
TEST(CabiPeek, EndNullAndWrongHandles) {
  scratch_dir dir;
  read_handle h(dir, abc(), "end.blf");
  VBLObjectHeaderBase base;
  for (int i = 0; i < 3; ++i) {
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    ASSERT_EQ(BLSkipObject(h.get(), &base), 1);
  }
  VBLObjectHeaderBase end = filled_base();
  EXPECT_EQ(BLPeekObject(h.get(), &end), 0);
  const VBLObjectHeaderBase canary = filled_base();
  EXPECT_TRUE(same_bytes(&end, &canary, sizeof canary));
  EXPECT_EQ(BLSkipObject(h.get(), &end), 0);  // nothing left to skip

  read_handle h2(dir, abc(), "null.blf");
  std::uint64_t ts = 0;
  EXPECT_EQ(BLPeekObject(h2.get(), nullptr), 0);
  ASSERT_TRUE(blfx::test::peek(h2.get(), base));
  EXPECT_EQ(BLPeekTimestamp(h2.get(), nullptr, &ts), 0);
  EXPECT_EQ(BLPeekTimestamp(h2.get(), &base, nullptr), 0);
  EXPECT_EQ(BLSkipObject(h2.get(), nullptr), 0);
  EXPECT_EQ(BLReadObjectSecure(h2.get(), nullptr, 56), 0);
  // Still announced after them: A reads.
  guarded_buffer a(56);
  a.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h2.get(), a.object(), 56), 1);
  expect_next_is(h2.get(), id_b);

  BLHANDLE w = BLCreateFile(blfx::test::narrow(dir / "w.blf").c_str(), 0x40000000u);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  base = filled_base();
  EXPECT_EQ(BLPeekObject(w, &base), 0);
  EXPECT_EQ(BLPeekTimestamp(w, &base, &ts), 0);
  EXPECT_EQ(BLSkipObject(w, &base), 0);
  guarded_buffer b(56);
  EXPECT_EQ(BLReadObjectSecure(w, b.object(), 56), 0);
  EXPECT_EQ(b.changed_from(0), 0u);
  EXPECT_EQ(BLCloseHandle(w), 1);
  EXPECT_EQ(BLPeekObject(w, &base), 0);  // closed
  EXPECT_EQ(BLPeekObject(nullptr, &base), 0);
  EXPECT_EQ(BLPeekObject(BLINVALID_HANDLE_VALUE, &base), 0);
}

// The objects of a valid closing tail are never announced: a file of five
// CAN messages and a tail of two type-115 objects peeks five objects, then
// nothing (docs/format-notes.md §15).
TEST(CabiPeek, TailObjectsNeverReturned) {
  scratch_dir dir;
  const blfx::test::tail_file tf;
  read_handle h(dir, "tail.blf", tf.bytes());
  VBLObjectHeaderBase base;
  int n = 0;
  while (blfx::test::peek(h.get(), base)) {
    EXPECT_EQ(base.mObjectType, 86u);
    ASSERT_EQ(BLSkipObject(h.get(), &base), 1);
    ++n;
  }
  EXPECT_EQ(n, 5);
  EXPECT_EQ(BLSkipObject(h.get(), &base), 0);
}

// The call orders that crashed the reference library or left its stream
// unusable: a read without a peek, a zeroed header to a read and to a skip,
// buffer sizes 0, 1 and 15, and a second peek. Each fails with 0 and the
// stream stays usable, the announced object still announced.
TEST(CabiRead, CallOrderRegressions) {
  scratch_dir dir;
  const auto objects = abc();
  read_handle h(dir, objects, "order.blf");
  guarded_buffer b(56);
  std::memcpy(b.data(), objects[0].data(), 16);
  EXPECT_EQ(BLReadObjectSecure(h.get(), b.object(), 56), 0);  // no peek
  EXPECT_EQ(b.changed_from(16), 0u);

  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));  // A: the read moved nothing
  EXPECT_EQ(base.mObjectSize, 56u);
  VBLObjectHeaderBase zeroed;
  std::memset(&zeroed, 0, sizeof zeroed);
  guarded_buffer z(56);
  std::memset(z.data(), 0, 16);
  EXPECT_EQ(BLReadObjectSecure(h.get(), z.object(), 56), 0);
  EXPECT_EQ(z.changed_from(16), 0u);
  EXPECT_EQ(BLSkipObject(h.get(), &zeroed), 0);
  const std::vector<unsigned char> image(b.data(), b.data() + 56 + 64);
  for (const std::size_t size : {std::size_t{0}, std::size_t{1}, std::size_t{15}}) {
    EXPECT_EQ(BLReadObjectSecure(h.get(), b.object(), size), 0) << size;
    EXPECT_EQ(std::vector<unsigned char>(b.data(), b.data() + 56 + 64), image) << size;
  }
  VBLObjectHeaderBase second = filled_base();
  EXPECT_EQ(BLPeekObject(h.get(), &second), 0);
  // A is still announced and reads whole.
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 56), 1);
  EXPECT_TRUE(same_bytes(b.data(), objects[0].data(), 56));
  expect_next_is(h.get(), id_b);
  expect_next_is(h.get(), id_c);
  EXPECT_FALSE(blfx::test::peek(h.get(), base));
}

// The read without a buffer size fails and leaves the announced object
// announced: the sized read then returns it.
TEST(CabiRead, ReadObjectReturns0KeepsPending) {
  scratch_dir dir;
  const auto objects = abc();
  read_handle h(dir, objects, "obsolete.blf");
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  guarded_buffer b(56);
  b.put_base(base);
  EXPECT_EQ(BLReadObject(h.get(), b.object()), 0);
  EXPECT_EQ(b.changed_from(16), 0u);
  VBLObjectHeaderBase second = filled_base();
  EXPECT_EQ(BLPeekObject(h.get(), &second), 0);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 56), 1);
  EXPECT_TRUE(same_bytes(b.data(), objects[0].data(), 56));
  expect_next_is(h.get(), id_b);
}

// With an object announced, a skip needs the header that names it
// (signature and type number); another fails and the object stays
// announced.
TEST(CabiSkip, WithPeekNeedsMatchingHeader) {
  scratch_dir dir;
  read_handle h(dir, abc(), "match.blf");
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  VBLObjectHeaderBase other = base;
  other.mObjectType = 87;
  EXPECT_EQ(BLSkipObject(h.get(), &other), 0);
  other = base;
  other.mSignature = 0x4A424F4Du;
  EXPECT_EQ(BLSkipObject(h.get(), &other), 0);
  VBLObjectHeaderBase second = filled_base();
  EXPECT_EQ(BLPeekObject(h.get(), &second), 0);
  // The size and the header version are not compared.
  other = base;
  other.mObjectSize = 0;
  other.mHeaderVersion = 9;
  EXPECT_EQ(BLSkipObject(h.get(), &other), 1);
  expect_next_is(h.get(), id_b);
}

// Without a peek, a skip frames the next object and passes over it:
// exactly one object, 1 while there is one, 0 at the end.
TEST(CabiSkip, WithoutPeekSkipsOne) {
  scratch_dir dir;
  read_handle h(dir, abc(), "skip.blf");
  VBLObjectHeaderBase base = filled_base();
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);  // A
  expect_next_is(h.get(), id_b);
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);  // C
  EXPECT_EQ(BLSkipObject(h.get(), &base), 0);  // the end
  EXPECT_FALSE(blfx::test::peek(h.get(), base));
}

// The objects-read count (the statistics' +28, format-notes §18) and the
// position across skips: twelve CAN messages split over compressed
// containers (an object's bytes in two or three of them), each passed over
// in turn by a peek and a skip, a skip without a peek, or a peek and a
// read. Each counts once and the next peek names the next object; at the
// end the peek fails and the skip returns 0.
TEST(CabiSkip, AfterPeekCountsOnceAndMovesOn) {
  scratch_dir dir;
  std::vector<std::byte> stream;
  for (std::uint32_t i = 0; i < 12; ++i) {
    blfx::test::append(stream, can_at(1000000 * (i + 1), 0x100 + i, i + 1));
  }
  blfx::test::blf_builder b;
  blfx::test::container_options z;
  z.level = 6;
  b.split(stream, {100, 37, 200, 23}, z);
  read_handle h(dir, "counted.blf", b.bytes());
  const auto objects_read = [&] {
    VBLFileStatistics st{};
    st.mStatisticsSize = 32;
    EXPECT_EQ(BLGetFileStatistics(h.get(), &st), 1);
    return st.mObjectsRead;
  };
  for (std::uint32_t i = 0; i < 12; ++i) {
    SCOPED_TRACE(testing::Message() << "object " << i);
    VBLObjectHeaderBase base;
    if (i % 3 == 2) {
      expect_next_is(h.get(), 0x100 + i);
    } else {
      if (i % 3 == 0) {
        ASSERT_TRUE(blfx::test::peek(h.get(), base));
        ASSERT_EQ(base.mObjectSize, 56u);
      } else {
        base = filled_base();
      }
      ASSERT_EQ(BLSkipObject(h.get(), &base), 1);
    }
    EXPECT_EQ(objects_read(), i + 1);
  }
  VBLObjectHeaderBase base;
  EXPECT_FALSE(blfx::test::peek(h.get(), base));
  base = filled_base();
  EXPECT_EQ(BLSkipObject(h.get(), &base), 0);
  EXPECT_EQ(objects_read(), 12u);
}

// Without a peek the caller's header is neither compared nor written: a
// header whose size field is 0, and one that names the next object
// exactly, each skip that one object, the stream usable after it.
TEST(CabiSkip, WithoutPeekIgnoresHeader) {
  scratch_dir dir;
  const auto objects = abc();
  {
    read_handle h(dir, objects, "size0.blf");
    VBLObjectHeaderBase base;
    std::memcpy(&base, objects[0].data(), sizeof base);
    base.mObjectSize = 0;
    const VBLObjectHeaderBase before = base;
    EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
    EXPECT_TRUE(same_bytes(&base, &before, sizeof base));
    expect_next_is(h.get(), id_b);
    expect_next_is(h.get(), id_c);
  }
  {
    read_handle h(dir, objects, "size56.blf");
    VBLObjectHeaderBase base;
    std::memcpy(&base, objects[0].data(), sizeof base);
    const VBLObjectHeaderBase before = base;
    EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
    EXPECT_TRUE(same_bytes(&base, &before, sizeof base));
    expect_next_is(h.get(), id_b);
    expect_next_is(h.get(), id_c);
  }
}

// A file of A, `object` followed by `pad` bytes of 0x5A, and S, in one
// stored container. The pad bytes are not zero, so a reader that did not
// skip them would not find S by the padding-anomaly rule either
// (docs/format-notes.md §7: only zero bytes may lie before an object found
// off its expected position).
std::vector<std::byte> padded_file(const std::vector<std::byte>& object, std::size_t pad) {
  std::vector<std::byte> payload;
  blfx::test::append(payload, can_at(1000000, blfx::test::id_a));
  blfx::test::append(payload, object, pad, std::byte{0x5A});
  blfx::test::append(payload, can_at(3000000, blfx::test::id_s, 3));
  blfx::test::blf_builder b;
  b.container(payload);
  return b.bytes();
}

// One object of `type` and `size` with `pad` pad bytes after it, between
// A and S: read on one handle, skipped after a peek on another, and
// skipped without a peek on a third.
void expect_verbatim(const scratch_dir& dir, std::uint32_t type, std::uint32_t size, std::size_t pad) {
  const std::string name = "type_" + std::to_string(type) + "_" + std::to_string(size);
  SCOPED_TRACE(name);
  const auto object = blfx::test::make_object(type, size, 9);
  const auto file = padded_file(object, pad);
  {
    read_handle h(dir, (name + "_read.blf").c_str(), file);
    expect_next_is(h.get(), blfx::test::id_a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    ASSERT_EQ(base.mObjectType, type);
    ASSERT_EQ(base.mObjectSize, size);
    const std::size_t buffer_size = std::size_t{size} + 8;
    guarded_buffer b(buffer_size);
    b.put_base(base);
    ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), buffer_size), 1);
    EXPECT_TRUE(same_bytes(b.data(), object.data(), size));
    for (std::size_t i = size; i < buffer_size; ++i) {
      EXPECT_EQ(b[i], 0u) << "byte " << i;
    }
    EXPECT_TRUE(b.guard_intact());
    expect_next_is(h.get(), blfx::test::id_s);
    EXPECT_FALSE(blfx::test::peek(h.get(), base));
  }
  {
    read_handle h(dir, (name + "_skip.blf").c_str(), file);
    expect_next_is(h.get(), blfx::test::id_a);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h.get(), base));
    ASSERT_EQ(BLSkipObject(h.get(), &base), 1);
    expect_next_is(h.get(), blfx::test::id_s);
  }
  {
    read_handle h(dir, (name + "_skip_unpeeked.blf").c_str(), file);
    expect_next_is(h.get(), blfx::test::id_a);
    VBLObjectHeaderBase base = filled_base();
    ASSERT_EQ(BLSkipObject(h.get(), &base), 1);
    expect_next_is(h.get(), blfx::test::id_s);
  }
}

// Objects that are not pointer types, read and skipped through the C
// calls (docs/format-notes.md §7, §18): a fixed-size type (1, the 48-byte
// CAN message); the types without a documented layout 29, 30, 45 and 100
// and the unknown type numbers 200, 256 and 0xFFFFFFFF (the last two past
// the type table), each at the odd size 45, which none of them pads; and
// type 90, which has no documented layout but is padded: at 69 bytes one
// pad byte follows it. The fixed-size types of the 2026 editions (108, 134,
// 136, 137, 138, 141) are read the same way, unpadded, at their structure's
// size and at the odd size 41. A read copies the object as stored,
// zeros after it up to the buffer size (the pad byte is not copied); a
// skip with the peeked header, and a skip without a peek, pass over it and
// its padding. Each time the next peek names S.
TEST(CabiRead, VerbatimTypesReadAndSkipped) {
  scratch_dir dir;
  expect_verbatim(dir, 1, 48, 0);
  for (const auto& [type, size] : {std::pair{108u, 40u}, std::pair{134u, 48u}, std::pair{136u, 40u},
                                   std::pair{137u, 48u}, std::pair{138u, 56u}, std::pair{141u, 72u}}) {
    expect_verbatim(dir, type, size, 0);
    expect_verbatim(dir, type, 41, 0);
  }
  for (const std::uint32_t type : {29u, 30u, 45u, 100u, 200u, 256u, 0xFFFFFFFFu}) {
    expect_verbatim(dir, type, 45, 0);
  }
  expect_verbatim(dir, 90, 69, 1);
}

}  // namespace
