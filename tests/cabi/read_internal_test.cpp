// A read handle's read state from inside (internal API: a static blfx
// only; docs/format-notes.md §18): a close releases the held object and the
// blocks even while another holder keeps the entry, and the calls that do
// not move the stream leave a held object's bytes where they were.
#include "cabi/handles.hpp"

#include "cabi_files.hpp"
#include "read_files.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace {

using blfx::detail::cabi::handle_entry;

// The type-120 reference object with a frame length of 11: its frame runs
// one byte past its end, so a read takes its bytes and refuses it.
std::vector<std::byte> frame_past_end() {
  auto o = blfx::test::ethernet_frame_ex_reference();
  blfx::test::put_field(o, 54, 11, 2);
  return o;
}

// A close while a refused object is held and a read's block is outstanding:
// the entry, kept by another holder past the close, holds no announced
// object, no held bytes (a view into the destroyed reader), no block and no
// read record.
TEST(CabiReadInternal, CloseReleasesTheReadState) {
  blfx::test::scratch_dir dir;
  // Opened by hand: the close below is the test's.
  const auto path = dir / "close.blf";
  blfx::test::write_file(path, blfx::test::one_container_file({blfx::test::can_at(1000000, blfx::test::id_a),
                                                               blfx::test::ethernet_frame_ex_reference(),
                                                               frame_past_end(),
                                                               blfx::test::can_at(3000000, blfx::test::id_s, 3)}));
  BLHANDLE h = BLCreateFile(blfx::test::narrow(path).c_str(), blfx::test::cabi_read_mode);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  blfx::test::expect_next_is(h, blfx::test::id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h, base));
  blfx::test::guarded_buffer good(72 + 64);
  good.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h, good.object(), good.size()), 1);  // its frame bytes in a block
  ASSERT_TRUE(blfx::test::peek(h, base));
  blfx::test::guarded_buffer refused(72 + 64);
  refused.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h, refused.object(), refused.size()), 0);  // held

  const std::shared_ptr<handle_entry> entry = blfx::detail::cabi::registry().find(h);
  ASSERT_NE(entry, nullptr);
  {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    ASSERT_TRUE(entry->reading.pending.has_value());
    ASSERT_TRUE(entry->reading.taken.has_value());
    ASSERT_EQ(entry->reading.blocks.size(), 1u);
    ASSERT_EQ(entry->reading.read_records.size(), 1u);
  }
  EXPECT_EQ(BLCloseHandle(h), 1);
  {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    EXPECT_TRUE(entry->closed);
    EXPECT_FALSE(entry->read.has_value());
    EXPECT_FALSE(entry->reading.pending.has_value());
    EXPECT_FALSE(entry->reading.taken.has_value());  // never dereferenced here
    EXPECT_TRUE(entry->reading.blocks.empty());
    EXPECT_TRUE(entry->reading.read_records.empty());
  }
}

// The statistics calls and the comment-attribute count, made while a
// refused object is held, leave its held bytes as they were: the same
// address and the same contents (they call nothing that moves the reader).
TEST(CabiReadInternal, HeldBytesSurviveStatisticsAndAttributeCount) {
  blfx::test::scratch_dir dir;
  const blfx::test::read_handle h(dir, "held.blf",
                                  blfx::test::one_container_file(blfx::test::around(frame_past_end())));
  blfx::test::expect_next_is(h.get(), blfx::test::id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  blfx::test::guarded_buffer b(72 + 64);
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), b.size()), 0);

  const std::shared_ptr<handle_entry> entry = blfx::detail::cabi::registry().find(h.get());
  ASSERT_NE(entry, nullptr);
  const std::byte* held_at = nullptr;
  std::vector<std::byte> held;
  {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    ASSERT_TRUE(entry->reading.taken.has_value());
    held_at = entry->reading.taken->bytes().data();
    held.assign(entry->reading.taken->bytes().begin(), entry->reading.taken->bytes().end());
  }
  ASSERT_EQ(held, frame_past_end());

  VBLFileStatistics st{};
  st.mStatisticsSize = 32;
  EXPECT_EQ(BLGetFileStatistics(h.get(), &st), 1);
  VBLFileStatisticsEx ex{};
  ex.mStatisticsSize = 136;
  EXPECT_EQ(BLGetFileStatisticsEx(h.get(), &ex), 1);
  std::uint32_t count = 7;
  EXPECT_EQ(BLGetNumCommentAttributes(h.get(), &count), 1);
  EXPECT_EQ(count, 0u);

  {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    ASSERT_TRUE(entry->reading.pending.has_value());
    ASSERT_TRUE(entry->reading.taken.has_value());
    EXPECT_EQ(entry->reading.taken->bytes().data(), held_at);
    EXPECT_EQ(std::vector<std::byte>(entry->reading.taken->bytes().begin(), entry->reading.taken->bytes().end()),
              held);
  }
  EXPECT_EQ(BLReadObjectSecure(h.get(), b.object(), b.size()), 0);  // the same refusal
  EXPECT_EQ(b.changed_from(16), 0u);
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
  blfx::test::expect_next_is(h.get(), blfx::test::id_s);
}

}  // namespace
