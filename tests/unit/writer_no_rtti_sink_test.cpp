// A caller's sink built without RTTI (no_rtti_sink.cpp) given to
// writer::create(sink): the writer tells blfx's own file sinks from a
// caller's sink through the file-sink registry, never by looking at the
// sink's type (a dynamic_cast on this sink would be undefined, and crashes),
// and flushes it with its flush() at close, set_sync_on_close(false) or not.
//
// Its own executable (tests/CMakeLists.txt), not built with
// UndefinedBehaviorSanitizer, whose vptr check needs RTTI in the object.
#include "blf_builder.hpp"
#include "no_rtti_sink.hpp"
#include "writer_helpers.hpp"

#include <blfx/writer.hpp>

#include <gtest/gtest.h>

#include <utility>

TEST(SyncOnClose, CallerSinkWithoutRtti) {
  for (const bool on : {true, false}) {
    SCOPED_TRACE(on ? "on" : "off");
    blfx::test::no_rtti_state state;
    auto made = blfx::writer::create(blfx::test::make_no_rtti_sink(state));
    ASSERT_TRUE(made.has_value());
    blfx::writer w = std::move(made).value();
    ASSERT_TRUE(w.set_sync_on_close(on).has_value());
    ASSERT_TRUE(blfx::test::write_bytes(w, blfx::test::make_object(86, 56, 1)).has_value());
    ASSERT_TRUE(w.close().has_value());
    EXPECT_EQ(state.flushes, 1);
    EXPECT_EQ(state.rewrites, 1);
  }
}
