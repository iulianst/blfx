// BLEnumMetadata (BINLOG manual §2.30; docs/format-notes.md §15, §18): its
// return values, the copy handed to the callback (the exact length, a NUL
// after it), stopping, a pending peek left pending, a file read halfway,
// re-entry from the callback refused, and BLSeekTime with documents (seek
// key 0).
#include "cabi_files.hpp"
#include "metadata_file.hpp"

#include <blfx/binlog_compat.h>
#include <blfx/options.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using blfx::test::byte_vector;
using blfx::test::doc_text;
using blfx::test::narrow;
using blfx::test::scratch_dir;

constexpr uint32_t read_mode = 0x80000000u;
constexpr uint32_t write_mode = 0x40000000u;
constexpr std::uint64_t ms = 1000000;

struct got_document {
  byte_vector bytes;
  std::uint8_t type = 0;
  bool nul_after = false;
};

struct collector {
  std::vector<got_document> documents;
  std::size_t stop_after = 0;  // 0: never
};

int BLFX_CALLBACK_CALL collect(const char* data, uint32_t length, uint8_t type, void* context) {
  auto& c = *static_cast<collector*>(context);
  got_document d;
  d.bytes.resize(length);
  std::memcpy(d.bytes.data(), data, length);
  d.type = type;
  d.nul_after = data[length] == '\0';
  c.documents.push_back(std::move(d));
  return c.stop_after == 0 || c.documents.size() < c.stop_after ? 1 : 0;
}

// Writes `documents` (type i + 1 each) between CAN objects at 1 ms steps
// with blfx's C++ writer.
std::filesystem::path write_documents(const scratch_dir& dir, const char* name, const std::vector<byte_vector>& documents) {
  const std::filesystem::path p = dir / name;
  auto w = blfx::writer::create(p);
  if (!w) {
    throw std::runtime_error("create failed");
  }
  std::uint64_t t = ms;
  for (std::size_t i = 0; i < documents.size(); ++i) {
    const byte_vector can = blfx::test::can_object(t, static_cast<std::uint32_t>(i + 1));
    auto view = blfx::object_view::from_bytes(can);
    if (!view || !w.value().write(view.value())) {
      throw std::runtime_error("write failed");
    }
    t += ms;
    if (!w.value().write_metadata(std::span<const std::byte>(documents[i]), static_cast<std::uint8_t>(i + 1))) {
      throw std::runtime_error("write_metadata failed");
    }
  }
  const byte_vector last = blfx::test::can_object(t, 99);
  auto view = blfx::object_view::from_bytes(last);
  if (!view || !w.value().write(view.value()) || !w.value().close()) {
    throw std::runtime_error("close failed");
  }
  return p;
}

// Peeks the next object; its type, or 0 at the end.
std::uint32_t peek_type(BLHANDLE h, VBLObjectHeaderBase& base) {
  std::memset(&base, 0, sizeof base);
  return BLPeekObject(h, &base) == 1 ? base.mObjectType : 0;
}

// Reads the object a peek announced in `base`; its size, or 0.
std::uint32_t read_peeked(BLHANDLE h, const VBLObjectHeaderBase& base) {
  std::vector<std::uint64_t> buffer(1024);
  auto* object = reinterpret_cast<VBLObjectHeaderBase*>(buffer.data());
  std::memcpy(buffer.data(), &base, sizeof base);
  if (BLReadObjectSecure(h, object, buffer.size() * sizeof(std::uint64_t)) != 1) {
    return 0;
  }
  const std::uint32_t size = object->mObjectSize;
  BLFreeObject(h, object);
  return size;
}

}  // namespace

// Return values, the copy, stopping, a pending peek, a file read halfway.
TEST(CabiMetadata, Calls) {
  scratch_dir dir;
  const std::vector<byte_vector> docs{doc_text(23, 1), doc_text(5000, 2), doc_text(1, 3)};
  const auto p = write_documents(dir, "docs.blf", docs);

  // A write handle and a null callback: 0.
  BLHANDLE w = BLCreateFile(narrow(dir / "w.blf").c_str(), write_mode);
  ASSERT_NE(w, BLINVALID_HANDLE_VALUE);
  collector c;
  EXPECT_EQ(BLEnumMetadata(w, collect, &c), 0);
  EXPECT_EQ(BLCloseHandle(w), 1);
  EXPECT_TRUE(c.documents.empty());

  BLHANDLE h = BLCreateFile(narrow(p).c_str(), read_mode);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  EXPECT_EQ(BLEnumMetadata(h, nullptr, &c), 0);

  // Every document: the exact bytes and length, a NUL after them, its type.
  ASSERT_EQ(BLEnumMetadata(h, collect, &c), 1);
  ASSERT_EQ(c.documents.size(), docs.size());
  for (std::size_t i = 0; i < docs.size(); ++i) {
    EXPECT_EQ(c.documents[i].bytes, docs[i]);
    EXPECT_EQ(c.documents[i].type, i + 1);
    EXPECT_TRUE(c.documents[i].nul_after);
  }

  // A callback returning 0 stops the call, which returns 1.
  collector one;
  one.stop_after = 1;
  EXPECT_EQ(BLEnumMetadata(h, collect, &one), 1);
  EXPECT_EQ(one.documents.size(), 1u);

  // A pending peek stays pending: the next read returns the peeked object.
  VBLObjectHeaderBase base;
  ASSERT_EQ(peek_type(h, base), 86u);
  collector again;
  EXPECT_EQ(BLEnumMetadata(h, collect, &again), 1);
  EXPECT_EQ(again.documents.size(), docs.size());
  std::uint64_t ts = 0;
  EXPECT_EQ(BLPeekTimestamp(h, &base, &ts), 1);  // still announced
  EXPECT_EQ(ts, ms);
  EXPECT_EQ(read_peeked(h, base), base.mObjectSize);

  // Halfway through the file (two more objects read), every document.
  ASSERT_EQ(peek_type(h, base), 65u);
  EXPECT_NE(read_peeked(h, base), 0u);
  collector halfway;
  EXPECT_EQ(BLEnumMetadata(h, collect, &halfway), 1);
  EXPECT_EQ(halfway.documents.size(), docs.size());
  ASSERT_EQ(peek_type(h, base), 86u);  // the read goes on where it was
  EXPECT_EQ(BLCloseHandle(h), 1);
}

// 1 also when entries name no document, a container is damaged, and the
// work bound is reached.
TEST(CabiMetadata, OneWhateverTheFileHolds) {
  scratch_dir dir;
  // Entries naming nothing and a damaged container between documents.
  {
    blfx::test::object_run ra;
    ra.add_document(doc_text(30, 4), 1);
    blfx::test::object_run rb;
    rb.add_document(doc_text(31, 5), 2);
    blfx::test::metadata_file f;
    const std::uint64_t ka = f.add(ra.bytes());
    blfx::test::container_options damaged;
    damaged.method = 2;
    damaged.declared_length = 56;
    damaged.data = byte_vector(40, std::byte{0x5A});
    f.add(blfx::test::can_object(), damaged);
    const std::uint64_t kb = f.add(rb.bytes());
    f.close(std::vector<blfx::test::entry_place>{{ka + 8, 0}, {ka, 0}, {kb, 3}, {kb, 0}});
    blfx::test::write_file(dir / "damaged.blf", f.bytes());
    BLHANDLE h = BLCreateFile(narrow(dir / "damaged.blf").c_str(), read_mode);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    collector c;
    EXPECT_EQ(BLEnumMetadata(h, collect, &c), 1);
    EXPECT_EQ(c.documents.size(), 2u);
    EXPECT_EQ(BLCloseHandle(h), 1);
  }
  // The work bound: 2,000 duplicates of a 1 MiB document.
  {
    blfx::test::object_run r;
    r.add_document(doc_text(1 << 20, 6), 1);
    blfx::test::metadata_file f;
    const std::uint64_t k = f.add(r.bytes());
    f.close(std::vector<blfx::test::entry_place>(2000, {k, 0}));
    blfx::test::write_file(dir / "bound.blf", f.bytes());
    BLHANDLE h = BLCreateFile(narrow(dir / "bound.blf").c_str(), read_mode);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    collector c;
    EXPECT_EQ(BLEnumMetadata(h, collect, &c), 1);
    EXPECT_GE(c.documents.size(), 1u);
    EXPECT_LT(c.documents.size(), 2000u);
    EXPECT_EQ(BLCloseHandle(h), 1);
  }
}

namespace {

struct reentry {
  BLHANDLE handle = nullptr;
  int calls = 0;
  int read_answer = -1;
  int close_answer = -1;
  int nested_answer = -1;
};

int BLFX_CALLBACK_CALL call_back_in(const char*, uint32_t, uint8_t, void* context) {
  auto& r = *static_cast<reentry*>(context);
  ++r.calls;
  std::vector<std::uint64_t> buffer(64);
  auto* object = reinterpret_cast<VBLObjectHeaderBase*>(buffer.data());
  object->mSignature = BL_OBJ_SIGNATURE;
  object->mHeaderSize = sizeof(VBLObjectHeaderBase);
  object->mObjectSize = 56;
  object->mObjectType = 86;
  r.read_answer = BLReadObjectSecure(r.handle, object, buffer.size() * sizeof(std::uint64_t));
  r.close_answer = BLCloseHandle(r.handle);
  collector inner;
  r.nested_answer = BLEnumMetadata(r.handle, collect, &inner);
  return 1;
}

}  // namespace

// From the callback, BLReadObjectSecure, BLCloseHandle and a nested
// BLEnumMetadata on the same handle return 0 at once; the handle is usable
// afterwards. A deadlock ends the test after 30 s (exit 3).
TEST(CabiMetadata, ReentryRefused) {
  scratch_dir dir;
  const auto p = write_documents(dir, "re.blf", {doc_text(20, 7), doc_text(21, 8)});
  BLHANDLE h = BLCreateFile(narrow(p).c_str(), read_mode);
  ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
  reentry r;
  r.handle = h;
  std::packaged_task<int()> run([&] { return BLEnumMetadata(h, call_back_in, &r); });
  std::future<int> result = run.get_future();
  std::thread runner(std::move(run));
  if (result.wait_for(std::chrono::seconds(30)) != std::future_status::ready) {
    std::fputs("CabiMetadata.ReentryRefused: the enumeration did not return within 30 s\n", stderr);
    std::fflush(stderr);
    std::_Exit(3);
  }
  runner.join();
  EXPECT_EQ(result.get(), 1);
  EXPECT_EQ(r.calls, 2);
  EXPECT_EQ(r.read_answer, 0);
  EXPECT_EQ(r.close_answer, 0);
  EXPECT_EQ(r.nested_answer, 0);
  VBLObjectHeaderBase base;
  EXPECT_EQ(peek_type(h, base), 86u);
  EXPECT_EQ(BLCloseHandle(h), 1);
}

// BLSeekTime treats a document as an object with key 0: [doc][CAN 1 ms],
// a seek to 0 lands on the document; [CAN 1 ms][doc][CAN 3 ms], a seek to
// 2 ms lands on the 3 ms object.
TEST(CabiMetadata, SeekKeyZero) {
  scratch_dir dir;
  {
    const std::filesystem::path p = dir / "first.blf";
    auto w = blfx::writer::create(p);
    ASSERT_TRUE(w);
    ASSERT_TRUE(w.value().write_metadata(std::span<const std::byte>(doc_text(19, 9)), 1));
    const byte_vector can = blfx::test::can_object(ms, 1);
    auto v = blfx::object_view::from_bytes(can);
    ASSERT_TRUE(v && w.value().write(v.value()));
    ASSERT_TRUE(w.value().close());
    BLHANDLE h = BLCreateFile(narrow(p).c_str(), read_mode);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    ASSERT_EQ(BLSeekTime(h, 0, nullptr, nullptr, 0), 1);
    VBLObjectHeaderBase base;
    EXPECT_EQ(peek_type(h, base), 65u);
    EXPECT_EQ(BLCloseHandle(h), 1);
  }
  {
    const auto p = write_documents(dir, "middle.blf", {doc_text(19, 10)});
    BLHANDLE h = BLCreateFile(narrow(p).c_str(), read_mode);
    ASSERT_NE(h, BLINVALID_HANDLE_VALUE);
    ASSERT_EQ(BLSeekTime(h, 0, nullptr, nullptr, 0), 1);
    VBLObjectHeaderBase base;
    EXPECT_EQ(peek_type(h, base), 86u);
    ASSERT_EQ(BLSeekTime(h, 3 * ms / 2, nullptr, nullptr, 0), 1);
    EXPECT_EQ(peek_type(h, base), 86u);
    EXPECT_EQ(read_peeked(h, base), 56u);
    EXPECT_EQ(BLCloseHandle(h), 1);
  }
}
