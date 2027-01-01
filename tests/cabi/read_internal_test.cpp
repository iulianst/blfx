// A read handle's read state from inside (internal API: a static blfx
// only; docs/format-notes.md §18): a close releases the held object and the
// blocks, the calls that do not
// move the stream leave a held object's bytes where they were, a free keeps
// its block's entry (emptied) for the next read, and a read's block is
// written whole.
#include "cabi/handles.hpp"
#include "cabi/memory_form.hpp"

#include "cabi_files.hpp"
#include "read_files.hpp"

#include <blfx/binlog_compat.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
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
// the entry, which outlives the close, holds no read state any more: no
// announced object, no held bytes (a view into the destroyed reader), no
// block and no read record.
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

  handle_entry* const entry = blfx::detail::cabi::registry().find(h);
  ASSERT_NE(entry, nullptr);
  {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    ASSERT_TRUE(entry->reading->pending.has_value());
    ASSERT_TRUE(entry->reading->taken.has_value());
    ASSERT_EQ(entry->reading->blocks.size(), 1u);
    // One record for each distinct buffer address read into: the refused
    // read's is kept too, beside the successful one's (and the record of
    // the buffer A was read into, unless a later buffer took its address).
    const auto& reading = *entry->reading;
    const auto good_record = reading.record_of(reinterpret_cast<std::uintptr_t>(good.data()));
    const auto refused_record = reading.record_of(reinterpret_cast<std::uintptr_t>(refused.data()));
    ASSERT_TRUE(good_record.has_value());
    ASSERT_TRUE(refused_record.has_value());
    EXPECT_EQ(*good_record, good.size());
    EXPECT_EQ(*refused_record, refused.size());
    EXPECT_GE(reading.record_count(), 2u);
    EXPECT_LE(reading.record_count(), 3u);
  }
  EXPECT_EQ(BLCloseHandle(h), 1);
  {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    EXPECT_EQ(entry->handle.load(), 0u);
    EXPECT_FALSE(entry->read.has_value());
    EXPECT_FALSE(entry->reading.has_value());  // the held view, blocks and records with it
  }
}

// A refused or failed read records its buffer like a successful one,
// replacing an earlier record at that address
// (format-notes §18): the type-120 reference read into a buffer with its
// full size records that size; the refused object read into the same
// buffer with 24 bytes replaces it with 24; a read refused by its size
// check (8 bytes) records 8 for its own buffer.
TEST(CabiReadInternal, RefusedReadRecordsTheBuffer) {
  blfx::test::scratch_dir dir;
  const blfx::test::read_handle h(
      dir, "records.blf",
      blfx::test::one_container_file({blfx::test::can_at(1000000, blfx::test::id_a),
                                      blfx::test::ethernet_frame_ex_reference(), frame_past_end(),
                                      blfx::test::can_at(3000000, blfx::test::id_s, 3)}));
  blfx::test::expect_next_is(h.get(), blfx::test::id_a);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  blfx::test::guarded_buffer b(72 + 64);
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), b.size()), 1);
  handle_entry* const entry = blfx::detail::cabi::registry().find(h.get());
  ASSERT_NE(entry, nullptr);
  const auto record_of = [&](const void* at) -> std::size_t {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    return entry->reading->record_of(reinterpret_cast<std::uintptr_t>(at)).value_or(0);
  };
  EXPECT_EQ(record_of(b.data()), b.size());
  ASSERT_TRUE(blfx::test::peek(h.get(), base));
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 24), 0);  // refused by the object check
  EXPECT_EQ(record_of(b.data()), 24u);
  blfx::test::guarded_buffer tiny(8);
  std::memcpy(tiny.data(), &base, 8);
  ASSERT_EQ(BLReadObjectSecure(h.get(), tiny.object(), 8), 0);  // refused by the size check
  EXPECT_EQ(record_of(tiny.data()), 8u);
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
  blfx::test::expect_next_is(h.get(), blfx::test::id_s);
}

// Every sized read records its buffer, whatever the type and the size, one
// record per distinct address, the latest read's size (format-notes §18),
// with CAN messages only (no pointers): a read with no object announced
// (56, refused), a read of A refused by its size check (8), A read (56),
// the next message read into a second buffer with a size of 20 (as stored,
// 1), S read into the first buffer (56), and a read with no object
// announced and a size of 3 into the first buffer. Two records throughout
// the reads into the first two buffers' addresses.
TEST(CabiReadInternal, EverySizedReadRecordsOncePerAddress) {
  blfx::test::scratch_dir dir;
  const blfx::test::read_handle h(
      dir, "plain_records.blf",
      blfx::test::one_container_file({blfx::test::can_at(1000000, blfx::test::id_a),
                                      blfx::test::can_at(2000000, 0x222, 2),
                                      blfx::test::can_at(3000000, blfx::test::id_s, 3)}));
  handle_entry* const entry = blfx::detail::cabi::registry().find(h.get());
  ASSERT_NE(entry, nullptr);
  const auto record_of = [&](const void* at) -> std::size_t {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    return entry->reading->record_of(reinterpret_cast<std::uintptr_t>(at)).value_or(0);
  };
  const auto records = [&] {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    return entry->reading->record_count();
  };
  blfx::test::guarded_buffer b(56);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 56), 0);  // nothing announced
  EXPECT_EQ(record_of(b.data()), 56u);
  EXPECT_EQ(records(), 1u);
  VBLObjectHeaderBase base;
  ASSERT_TRUE(blfx::test::peek(h.get(), base));  // A
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 8), 0);  // refused by the size check
  EXPECT_EQ(record_of(b.data()), 8u);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 56), 1);
  EXPECT_EQ(record_of(b.data()), 56u);
  EXPECT_EQ(records(), 1u);
  ASSERT_TRUE(blfx::test::peek(h.get(), base));  // 0x222
  blfx::test::guarded_buffer c(20);
  c.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), c.object(), 20), 1);
  EXPECT_EQ(record_of(c.data()), 20u);
  EXPECT_EQ(records(), 2u);
  ASSERT_TRUE(blfx::test::peek(h.get(), base));  // S
  b.put_base(base);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 56), 1);
  EXPECT_EQ(record_of(b.data()), 56u);
  ASSERT_EQ(BLReadObjectSecure(h.get(), b.object(), 3), 0);  // nothing announced
  EXPECT_EQ(record_of(b.data()), 3u);
  EXPECT_EQ(record_of(c.data()), 20u);
  EXPECT_EQ(records(), 2u);
}

// The latest sized read's record and the older ones (read_state::record):
// reads into two buffers taking turns, each time with another size, every
// record the latest size of its address, also once an address's latest
// record has moved behind another one's and back (an older record of that
// address must not come back), one record per address throughout; and the
// close drops them all. Plain CAN messages read as stored.
TEST(CabiReadInternal, LatestRecordShadowsOlderOne) {
  blfx::test::scratch_dir dir;
  std::vector<std::vector<std::byte>> objects;
  for (std::uint32_t i = 0; i < 6; ++i) {
    objects.push_back(blfx::test::can_at(1000000 * (i + 1), 0x100 + i, i + 1));
  }
  const auto path = dir / "turns.blf";
  blfx::test::write_file(path, blfx::test::one_container_file(objects));
  BLHANDLE h = BLCreateFile(blfx::test::narrow(path).c_str(), blfx::test::cabi_read_mode);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  handle_entry* const entry = blfx::detail::cabi::registry().find(h);
  ASSERT_NE(entry, nullptr);
  const auto record_of = [&](const void* at) -> std::size_t {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    return entry->reading->record_of(reinterpret_cast<std::uintptr_t>(at)).value_or(0);
  };
  const auto records = [&] {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    return entry->reading->record_count();
  };
  blfx::test::guarded_buffer a(56);
  blfx::test::guarded_buffer b(56);
  const std::size_t sizes[] = {56, 40, 48, 24, 56, 32};
  std::size_t last_a = 0;
  std::size_t last_b = 0;
  for (std::size_t i = 0; i < 6; ++i) {
    SCOPED_TRACE(testing::Message() << "read " << i);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h, base));
    blfx::test::guarded_buffer& into = i % 2 == 0 ? a : b;
    into.put_base(base);
    ASSERT_EQ(BLReadObjectSecure(h, into.object(), sizes[i]), 1);
    (i % 2 == 0 ? last_a : last_b) = sizes[i];
    EXPECT_EQ(record_of(a.data()), last_a);
    EXPECT_EQ(record_of(b.data()), last_b);
    EXPECT_EQ(records(), i == 0 ? 1u : 2u);
  }
  EXPECT_EQ(BLCloseHandle(h), 1);
  const std::lock_guard<std::mutex> lock(entry->mutex);
  EXPECT_FALSE(entry->reading.has_value());  // every record with it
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

  handle_entry* const entry = blfx::detail::cabi::registry().find(h.get());
  ASSERT_NE(entry, nullptr);
  const std::byte* held_at = nullptr;
  std::vector<std::byte> held;
  {
    const std::lock_guard<std::mutex> lock(entry->mutex);
    ASSERT_TRUE(entry->reading->taken.has_value());
    held_at = entry->reading->taken->bytes().data();
    held.assign(entry->reading->taken->bytes().begin(), entry->reading->taken->bytes().end());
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
    ASSERT_TRUE(entry->reading->pending.has_value());
    ASSERT_TRUE(entry->reading->taken.has_value());
    EXPECT_EQ(entry->reading->taken->bytes().data(), held_at);
    EXPECT_EQ(std::vector<std::byte>(entry->reading->taken->bytes().begin(), entry->reading->taken->bytes().end()),
              held);
  }
  EXPECT_EQ(BLReadObjectSecure(h.get(), b.object(), b.size()), 0);  // the same refusal
  EXPECT_EQ(b.changed_from(16), 0u);
  EXPECT_EQ(BLSkipObject(h.get(), &base), 1);
  blfx::test::expect_next_is(h.get(), blfx::test::id_s);
}

// A free keeps the entry of the block it freed, holding no block, and the
// next read of a pointer type takes it back with its own block; the close
// drops it (docs/format-notes.md §18). The type-120 reference twice after
// A, each read and freed.
TEST(CabiReadInternal, FreedEntryKeptEmptyAndReused) {
  blfx::test::scratch_dir dir;
  const auto path = dir / "spare.blf";
  blfx::test::write_file(path, blfx::test::one_container_file({blfx::test::can_at(1000000, blfx::test::id_a),
                                                               blfx::test::ethernet_frame_ex_reference(),
                                                               blfx::test::ethernet_frame_ex_reference()}));
  BLHANDLE h = BLCreateFile(blfx::test::narrow(path).c_str(), blfx::test::cabi_read_mode);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  handle_entry* const entry = blfx::detail::cabi::registry().find(h);
  ASSERT_NE(entry, nullptr);
  blfx::test::expect_next_is(h, blfx::test::id_a);
  for (int i = 0; i < 2; ++i) {
    SCOPED_TRACE(i);
    VBLObjectHeaderBase base;
    ASSERT_TRUE(blfx::test::peek(h, base));
    blfx::test::guarded_buffer b(72 + 64);
    b.put_base(base);
    ASSERT_EQ(BLReadObjectSecure(h, b.object(), b.size()), 1);
    const unsigned char* const frame = blfx::test::slot_at(b, 64);
    {
      const std::lock_guard<std::mutex> lock(entry->mutex);
      // The second read took the entry the first free kept.
      EXPECT_TRUE(entry->reading->spare_block.empty());
      ASSERT_EQ(entry->reading->blocks.size(), 1u);
      EXPECT_EQ(entry->reading->blocks.begin()->first, reinterpret_cast<std::uintptr_t>(frame));
      EXPECT_EQ(reinterpret_cast<const unsigned char*>(entry->reading->blocks.begin()->second.get()), frame);
    }
    ASSERT_EQ(BLFreeObject(h, b.object()), 1);
    {
      const std::lock_guard<std::mutex> lock(entry->mutex);
      EXPECT_TRUE(entry->reading->blocks.empty());
      ASSERT_FALSE(entry->reading->spare_block.empty());
      EXPECT_EQ(entry->reading->spare_block.mapped(), nullptr);  // its block freed by the free
    }
  }
  EXPECT_EQ(BLCloseHandle(h), 1);
  const std::lock_guard<std::mutex> lock(entry->mutex);
  EXPECT_FALSE(entry->reading.has_value());  // the kept record with it
}

// A type-72 object (system variable, CAN_and_General §3.15; its parts
// after a 64-byte fixed part) checked by hand with parts of 3 and 2 bytes
// ("ABC", "DE"), and a plan that places them in a block (fill()).
struct two_parts {
  const blfx::detail::cabi::memory_layout* layout = blfx::detail::cabi::find_memory_layout(72);
  std::vector<std::byte> object;
  blfx::detail::cabi::checked_object checked;

  two_parts() {
    object.assign(layout->start + 5, std::byte{0x11});
    for (std::size_t i = 0; i < 5; ++i) {
      object[layout->start + i] = static_cast<std::byte>(0x41 + i);
    }
    checked.object_size = object.size();
    checked.parts[0] = blfx::detail::cabi::part_extent{layout->start, 3, 3};
    checked.parts[1] = blfx::detail::cabi::part_extent{layout->start + 3, 2, 2};
  }

  // The block of `block_size` bytes, every byte 0xA5 before, as fill_block
  // leaves it with the parts planned at `first` and `second` (negative:
  // not in the block).
  std::vector<std::byte> fill(std::int64_t first, std::int64_t second, std::uint64_t block_size) const {
    blfx::detail::cabi::memory_plan plan;
    const std::int64_t offsets[2] = {first, second};
    for (std::size_t j = 0; j < 2; ++j) {
      plan.units[j] = checked.parts[j].units;
      plan.mem_bytes[j] = checked.parts[j].bytes;
      plan.slot_fits[j] = true;
      plan.in_block[j] = offsets[j] >= 0;
      plan.block_offset[j] = offsets[j] >= 0 ? static_cast<std::uint64_t>(offsets[j]) : 0;
    }
    plan.block_size = block_size;
    std::vector<std::byte> block(static_cast<std::size_t>(block_size), std::byte{0xA5});
    blfx::detail::cabi::fill_block(*layout, checked, plan, object, block);
    return block;
  }
};

// The bytes `text` as std::bytes, with every '.' a zero byte.
std::vector<std::byte> bytes_of(const char* text) {
  std::vector<std::byte> v;
  for (const char* p = text; *p != 0; ++p) {
    v.push_back(*p == '.' ? std::byte{0} : static_cast<std::byte>(*p));
  }
  return v;
}

// fill_block writes every byte of the block it is given, which a read
// allocates uninitialised (docs/format-notes.md §18): the parts where the
// plan puts them and the alignment gap before each one zeroed.
TEST(CabiReadInternal, FillBlockWritesEveryByte) {
  const two_parts t;
  ASSERT_NE(t.layout, nullptr);
  ASSERT_EQ(t.layout->parts.size(), 2u);
  EXPECT_EQ(t.fill(0, 8, 10), bytes_of("ABC.....DE"));  // as plan_memory_form places them
  EXPECT_EQ(t.fill(0, 3, 5), bytes_of("ABCDE"));
  EXPECT_EQ(t.fill(-1, 0, 2), bytes_of("DE"));       // the first part not in the block
  EXPECT_EQ(t.fill(-1, 4, 6), bytes_of("....DE"));   // a gap before the first part in it
}

#if !defined(_WIN32)
// A plan that would leave a byte of the block unwritten, or put a part
// before the previous one's end, is a bug in blfx and stops the process:
// bytes after the last part (a block of 12 for parts ending at 10), and a
// second part starting inside the first. Gtest death tests (fork) run on
// Linux only.
TEST(CabiReadInternal, FillBlockStopsOnUnwrittenBytes) {
  const two_parts t;
  ASSERT_NE(t.layout, nullptr);
  EXPECT_DEATH((void)t.fill(0, 8, 12), "a block byte left unwritten");
  EXPECT_DEATH((void)t.fill(-1, 0, 4), "a block byte left unwritten");
  EXPECT_DEATH((void)t.fill(0, 2, 5), "a part starts before the previous part's end");
}
#endif

}  // namespace
