// A writer busy writing an object, here from a typed write's encode_to or
// from a sink callback (blfx/writer.hpp): destroying,
// assigning to or moving from it aborts the program with a message, since
// the write would go on through a writer that is gone; and an object built
// in place committed to a slot the container no longer has (held bytes
// moved since) aborts too, a bug in blfx (internal API). Death tests (fork)
// run on Linux only, against a static blfx.
#include "blf_builder.hpp"
#include "failing_sink.hpp"
#include "writer_helpers.hpp"
#include "format/container_writer.hpp"

#include <blfx/options.hpp>
#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <span>
#include <utility>

namespace {

constexpr const char* busy_message =
    "blfx: a writer was destroyed, assigned to or moved from while it was busy writing an object \\(from "
    "encode_to, encode_with or a sink callback\\)";

blfx::writer make_writer() {
  auto made =
      blfx::writer::create(std::make_unique<blfx::test::failing_sink>(std::make_shared<blfx::test::sink_state>()));
  if (!made) {
    std::abort();
  }
  return std::move(made).value();
}

enum class action { destroy, assign_to, assign_from, move_from };

// encode_to does `act` to the writer that is writing it. The writers it
// makes to receive the busy one are leaked on purpose: one destroyed at the
// end of encode_to would abort with the same message for its own reason.
struct acting_encode {
  std::optional<blfx::writer>* w = nullptr;
  action act = action::destroy;
  blfx::result<std::uint64_t> encoded_size(const blfx::encode_options&) const { return std::uint64_t{32}; }
  blfx::result<void> encode_to(std::span<std::byte> out, const blfx::encode_options&) const {
    switch (act) {
      case action::destroy:
        w->reset();
        break;
      case action::assign_to:
        **w = make_writer();
        break;
      case action::assign_from: {
        auto* other = new blfx::writer(make_writer());
        *other = std::move(**w);
        break;
      }
      case action::move_from:
        (void)new blfx::writer(std::move(**w));
        break;
    }
    const auto object = blfx::test::make_object(86, 32, 1);
    std::copy(object.begin(), object.end(), out.begin());
    return {};
  }
};

void run(action act) {
  std::optional<blfx::writer> w;
  w.emplace(make_writer());
  (void)w->write(acting_encode{&w, act});
  std::exit(0);  // not reached when the writer aborts
}

}  // namespace

TEST(WriterBusyDeathTest, DestroyedInsideEncode) { EXPECT_DEATH(run(action::destroy), busy_message); }

TEST(WriterBusyDeathTest, AssignedToInsideEncode) { EXPECT_DEATH(run(action::assign_to), busy_message); }

TEST(WriterBusyDeathTest, AssignedFromInsideEncode) { EXPECT_DEATH(run(action::assign_from), busy_message); }

TEST(WriterBusyDeathTest, MovedFromInsideEncode) { EXPECT_DEATH(run(action::move_from), busy_message); }

// The same from a sink callback: the sink's write() does `act` to its
// writer during write(object_view) of an object that crosses into the next
// container, flush(), close(), and the close of the writer's destructor
// (assigning to it or moving from it there), and from the sink's size()
// during statistics(). The writers are made with new
// and leaked, as above.
enum class sink_path { write_view, flush, close, destructor, statistics };

class acting_sink : public blfx::test::failing_sink {
public:
  acting_sink(blfx::writer** w, action act, bool from_size)
      : failing_sink(std::make_shared<blfx::test::sink_state>()), w_(w), act_(act), from_size_(from_size) {}
  blfx::result<void> write(std::span<const std::byte> data) override {
    if (!from_size_) {
      act();
    }
    return failing_sink::write(data);
  }
  std::uint64_t size() const noexcept override {
    if (from_size_) {
      act();
    }
    return failing_sink::size();
  }

private:
  void act() const noexcept {
    if (*w_ != nullptr) {
      blfx::writer* const w = *w_;
      *w_ = nullptr;
      switch (act_) {
        case action::destroy:
          delete w;
          break;
        case action::assign_to:
          *w = make_writer();
          break;
        case action::assign_from: {
          auto* other = new blfx::writer(make_writer());
          *other = std::move(*w);
          break;
        }
        case action::move_from:
          (void)new blfx::writer(std::move(*w));
          break;
      }
    }
  }
  blfx::writer** w_;
  action act_;
  bool from_size_;
};

void run_sink(sink_path p, action act) {
  blfx::writer* armed = nullptr;
  auto made = blfx::writer::create(std::make_unique<acting_sink>(&armed, act, p == sink_path::statistics));
  if (!made) {
    std::abort();
  }
  auto* w = new blfx::writer(std::move(made).value());
  (void)blfx::test::write_bytes(*w, blfx::test::make_object(86, 40, 1));
  armed = w;
  switch (p) {
    case sink_path::write_view:
      (void)blfx::test::write_bytes(*w, blfx::test::make_object(86, 131072, 2));
      break;
    case sink_path::flush:
      (void)w->flush(blfx::flush_mode::container);
      break;
    case sink_path::close:
      (void)w->close();
      break;
    case sink_path::destructor:
      delete w;
      break;
    case sink_path::statistics:
      (void)w->statistics();
      break;
  }
  std::exit(0);  // not reached when the writer aborts
}

TEST(WriterBusyDeathTest, ActedOnFromASinkCallback) {
  for (const sink_path p : {sink_path::write_view, sink_path::flush, sink_path::close}) {
    for (const action act : {action::destroy, action::assign_to, action::assign_from, action::move_from}) {
      EXPECT_DEATH(run_sink(p, act), busy_message) << static_cast<int>(p) << " " << static_cast<int>(act);
    }
  }
  EXPECT_DEATH(run_sink(sink_path::destructor, action::assign_to), busy_message);
  EXPECT_DEATH(run_sink(sink_path::destructor, action::move_from), busy_message);
}

// The sink's size() during a top-level statistics() acting on the writer.
TEST(WriterBusyDeathTest, ActedOnFromSizeDuringStatistics) {
  for (const action act : {action::destroy, action::assign_to, action::assign_from, action::move_from}) {
    EXPECT_DEATH(run_sink(sink_path::statistics, act), busy_message) << static_cast<int>(act);
  }
}

// A slot taken before the container's held bytes moved is refused at its
// commit: held_ would otherwise move past what the slot covers.
TEST(ContainerSlotDeathTest, CommitAfterHeldMovedAborts) {
  const auto stale_commit = [] {
    auto made = blfx::detail::container_writer::make(144);
    if (!made) {
      std::abort();
    }
    blfx::detail::container_writer& c = made.value();
    blfx::test::failing_sink sink(std::make_shared<blfx::test::sink_state>());
    const blfx::detail::payload_slot slot = c.slot(100);
    (void)c.put(sink, blfx::test::make_object(86, 40, 1), 0);
    c.commit(slot, 0);
    std::exit(0);
  };
  EXPECT_DEATH(stale_commit(), "blfx: internal error: an object built in place was committed to a slot the container "
                               "no longer has");
}
