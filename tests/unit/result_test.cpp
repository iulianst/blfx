// blfx::result, blfx::error, blfx::exception and the error category.
#include <blfx/error.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

namespace {

// An error result, spelled as each result type takes it.
template <class T>
blfx::result<T> failed(blfx::errc code, std::string message = {}) {
  blfx::error e{code, 144, 0, 0, false, std::move(message)};
#if BLFX_RESULT_IS_STD_EXPECTED
  return std::unexpected<blfx::error>(std::move(e));
#else
  return e;
#endif
}

}  // namespace

TEST(Result, ValueThrowsOnError) {
  blfx::result<int> ok = 7;
  ASSERT_TRUE(ok.has_value());
  EXPECT_TRUE(static_cast<bool>(ok));
  EXPECT_EQ(ok.value(), 7);
  EXPECT_EQ(ok.value_or(9), 7);

  blfx::result<int> bad = failed<int>(blfx::errc::truncated, "ends at 144");
  ASSERT_FALSE(bad.has_value());
  EXPECT_FALSE(static_cast<bool>(bad));
  EXPECT_EQ(bad.error().code, blfx::errc::truncated);
  EXPECT_EQ(bad.error().file_offset, 144u);
  EXPECT_EQ(bad.value_or(9), 9);

#if BLFX_RESULT_IS_STD_EXPECTED
  try {
    static_cast<void>(bad.value());
    ADD_FAILURE() << "value() returned on an error";
  } catch (const std::bad_expected_access<blfx::error>& e) {
    EXPECT_EQ(e.error().code, blfx::errc::truncated);
  }
#else
  try {
    static_cast<void>(bad.value());
    ADD_FAILURE() << "value() returned on an error";
  } catch (const blfx::exception& e) {
    EXPECT_EQ(e.err().code, blfx::errc::truncated);
    EXPECT_EQ(e.err().file_offset, 144u);
    EXPECT_EQ(e.err().message, "ends at 144");
    EXPECT_NE(std::string_view{e.what()}.find("ends at 144"), std::string_view::npos);
  }
  // blfx::exception is a std::runtime_error.
  EXPECT_THROW(static_cast<void>(std::as_const(bad).value()), std::runtime_error);
  EXPECT_THROW(static_cast<void>(std::move(bad).value()), blfx::exception);
#endif
}

TEST(Result, VoidSpecialisation) {
  blfx::result<void> ok{};
  ASSERT_TRUE(ok.has_value());
  EXPECT_TRUE(static_cast<bool>(ok));
  EXPECT_NO_THROW(ok.value());

  blfx::result<void> bad = failed<void>(blfx::errc::not_supported);
  ASSERT_FALSE(bad.has_value());
  EXPECT_EQ(bad.error().code, blfx::errc::not_supported);
#if BLFX_RESULT_IS_STD_EXPECTED
  EXPECT_THROW(bad.value(), std::bad_expected_access<blfx::error>);
#else
  EXPECT_THROW(bad.value(), blfx::exception);
#endif

  // A move-only value is moved out.
  blfx::result<std::unique_ptr<int>> owned = std::make_unique<int>(5);
  ASSERT_TRUE(owned.has_value());
  std::unique_ptr<int> p = std::move(owned).value();
  ASSERT_NE(p, nullptr);
  EXPECT_EQ(*p, 5);
}

TEST(Result, ErrorCodeCategory) {
  const std::error_code ec = blfx::make_error_code(blfx::errc::corrupt_container);
  EXPECT_EQ(ec.value(), static_cast<int>(blfx::errc::corrupt_container));
  EXPECT_EQ(&ec.category(), &blfx::error_category());
  EXPECT_EQ(std::string_view{ec.category().name()}, "blfx");
  EXPECT_FALSE(ec.message().empty());

  // errc converts to std::error_code implicitly (is_error_code_enum).
  const std::error_code implicit = blfx::errc::not_blf;
  EXPECT_EQ(implicit, blfx::make_error_code(blfx::errc::not_blf));
  EXPECT_EQ(implicit, blfx::errc::not_blf);
  EXPECT_NE(implicit, ec);
  EXPECT_NE(implicit.message(), ec.message());
  EXPECT_EQ(static_cast<int>(blfx::errc::not_blf), 1);
}

// blfx::exception is copied when thrown and caught; a copy that could throw
// (std::bad_alloc copying the message) would end in std::terminate.
static_assert(std::is_nothrow_copy_constructible_v<blfx::exception>);
static_assert(std::is_nothrow_copy_assignable_v<blfx::exception>);

TEST(Result, ExceptionCopyKeepsError) {
  const blfx::exception original(blfx::error{blfx::errc::corrupt_object, 32, 0, 3, false, "osz 7"});
  const blfx::exception copy = original;  // NOLINT(performance-unnecessary-copy-initialization)
  EXPECT_EQ(copy.err().code, blfx::errc::corrupt_object);
  EXPECT_EQ(copy.err().file_offset, 32u);
  EXPECT_EQ(copy.err().object_index, 3u);
  EXPECT_EQ(copy.err().message, "osz 7");
  EXPECT_STREQ(copy.what(), original.what());

  // A move is a copy: the source still holds its error.
  blfx::exception source = original;
  const blfx::exception moved = std::move(source);
  EXPECT_EQ(moved.err().code, blfx::errc::corrupt_object);
  EXPECT_EQ(source.err().code, blfx::errc::corrupt_object);  // NOLINT(bugprone-use-after-move)
}

#if !BLFX_RESULT_IS_STD_EXPECTED
namespace {
// A value whose move constructor throws when asked to.
struct throws_on_move {
  int v = 0;
  bool fail = false;
  throws_on_move(int value, bool fail_moves) : v(value), fail(fail_moves) {}
  throws_on_move(const throws_on_move&) = default;
  throws_on_move(throws_on_move&& other) : v(other.v), fail(other.fail) {
    if (other.fail) {
      throw std::runtime_error("move failed");
    }
  }
  throws_on_move& operator=(const throws_on_move&) = default;
  throws_on_move& operator=(throws_on_move&&) = default;
};
}  // namespace

// Assigning a value over an error result runs T's move constructor after
// the error is gone; when it throws, the result must still be in a defined
// state: an error (errc::invalid_state), never a result holding nothing
// whose value() reads through a null pointer.
TEST(Result, AssignmentThatThrowsLeavesAnError) {
  blfx::result<throws_on_move> target = failed<throws_on_move>(blfx::errc::truncated);
  blfx::result<throws_on_move> source = throws_on_move(5, false);
  ASSERT_TRUE(source.has_value());
  source.value().fail = true;  // only the move inside the assignment throws
  EXPECT_THROW(target = std::move(source), std::runtime_error);
  ASSERT_FALSE(target.has_value());
  EXPECT_EQ(target.error().code, blfx::errc::invalid_state);
  EXPECT_THROW(static_cast<void>(target.value()), blfx::exception);
  EXPECT_THROW(static_cast<void>(std::as_const(target).value()), blfx::exception);
  EXPECT_THROW(static_cast<void>(std::move(target).value()), blfx::exception);
  EXPECT_EQ(std::as_const(target).value_or(throws_on_move(9, false)).v, 9);

  // A later assignment of a working value succeeds as usual.
  blfx::result<throws_on_move> fine = throws_on_move(7, false);
  target = fine;
  ASSERT_TRUE(target.has_value());
  EXPECT_EQ(target.value().v, 7);
}
#endif

namespace {
// Values whose moves never throw (like std::optional of a plain struct, which
// a reader's next() returns) and values whose moves may throw.
struct plain {
  int v = 0;
};
struct may_throw_on_move {
  may_throw_on_move() = default;
  may_throw_on_move(const may_throw_on_move&) = default;
  may_throw_on_move(may_throw_on_move&&) noexcept(false) {}
  may_throw_on_move& operator=(const may_throw_on_move&) = default;
  may_throw_on_move& operator=(may_throw_on_move&&) noexcept(false) { return *this; }
};
struct may_throw_on_move_assign {
  may_throw_on_move_assign() = default;
  may_throw_on_move_assign(const may_throw_on_move_assign&) = default;
  may_throw_on_move_assign(may_throw_on_move_assign&&) noexcept = default;
  may_throw_on_move_assign& operator=(const may_throw_on_move_assign&) = default;
  may_throw_on_move_assign& operator=(may_throw_on_move_assign&&) noexcept(false) { return *this; }
};
}  // namespace

// A result's move assignment is noexcept exactly when what it calls is: the
// moves of T and of blfx::error (as std::expected's and std::variant's).
static_assert(std::is_nothrow_move_assignable_v<blfx::result<int>>);
static_assert(std::is_nothrow_move_assignable_v<blfx::result<std::optional<plain>>>);
static_assert(!std::is_nothrow_move_assignable_v<blfx::result<may_throw_on_move>>);
static_assert(!std::is_nothrow_move_assignable_v<blfx::result<may_throw_on_move_assign>>);

// Move-assigning a function's result over a result, as a caller does with
// `r = reader.next()`, compiles with every warning an error (MSVC refused a
// noexcept assignment that holds a rethrow, C4297) and moves the content.
TEST(Result, MoveAssignmentFromACallResult) {
  const auto next = [](int i) -> blfx::result<std::optional<plain>> {
    if (i < 0) {
      return failed<std::optional<plain>>(blfx::errc::truncated);
    }
    if (i == 0) {
      return std::optional<plain>{};
    }
    return std::optional<plain>{plain{i}};
  };
  blfx::result<std::optional<plain>> r = next(1);
  ASSERT_TRUE(r.has_value() && r.value().has_value());
  EXPECT_EQ(r.value()->v, 1);
  r = next(-1);
  ASSERT_FALSE(r.has_value());
  EXPECT_EQ(r.error().code, blfx::errc::truncated);
  r = next(2);
  ASSERT_TRUE(r.has_value() && r.value().has_value());
  EXPECT_EQ(r.value()->v, 2);
  r = next(0);
  ASSERT_TRUE(r.has_value());
  EXPECT_FALSE(r.value().has_value());
}
