// blfx's error model: error codes, the error value, the exception that
// result::value() throws, std::error_code integration, and result<T>.
//
// Problems with a file's data and I/O problems are values (a result holding
// an error); only resource exhaustion (std::bad_alloc) propagates as an
// exception. Whether result<T> is blfx's own type or std::expected<T, error>
// is decided once, when blfx is configured (blfx/config.hpp), so the library
// and every consumer see the same type.
#ifndef BLFX_ERROR_HPP
#define BLFX_ERROR_HPP

#include <blfx/config.hpp>
#include <blfx/export.hpp>

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>

#if BLFX_RESULT_IS_STD_EXPECTED
#include <expected>
#else
#include <variant>
#endif

#ifdef _MSC_VER
// Exported classes have standard-library members and bases (C4251, C4275).
// A shared blfx and its consumer must use the same compiler and C++ runtime,
// as with any C++ DLL interface.
#pragma warning(push)
#pragma warning(disable : 4251 4275)
#endif

namespace blfx {

enum class errc {
  not_blf = 1,
  bad_header,
  io_error,
  truncated,
  corrupt_container,
  unsupported_compression,
  corrupt_object,
  too_large,      // a metadata enumeration's work bound was reached (blfx/metadata.hpp)
  invalid_object,
  invalid_argument,
  invalid_state,
  not_supported,
  end_of_file     // defined, never returned in release 1
};

struct error {
  errc code;
  std::uint64_t file_offset = 0, stream_offset = 0, object_index = 0;
  bool index_relative = false;
  std::string message;
};

// Thrown by result<T>::value() on an error (blfx's own result type only;
// under std::expected it is std::bad_expected_access<error>). Copying it
// never throws (the error is shared between copies, as std::runtime_error
// shares its message), so it is safe to throw and catch by value.
class BLFX_API exception : public std::runtime_error {
public:
  explicit exception(error e);
  // Declared so that no move constructor or move assignment exists: a move
  // copies, and err() is never left without an error.
  exception(const exception&) noexcept = default;
  exception& operator=(const exception&) noexcept = default;
  ~exception() override = default;
  const error& err() const noexcept;

private:
  std::shared_ptr<const error> err_;
};

BLFX_API const std::error_category& error_category() noexcept;
BLFX_API std::error_code make_error_code(errc) noexcept;

#if BLFX_RESULT_IS_STD_EXPECTED

template <class T>
using result = std::expected<T, error>;

#else

namespace detail {
// What a result holds after an assignment whose T constructor threw part-way
// (the old content was already gone): an error, never nothing. Making it
// allocates nothing (an empty message), so it cannot fail itself.
inline blfx::error lost_by_exception() noexcept { return blfx::error{errc::invalid_state, 0, 0, 0, false, {}}; }
}  // namespace detail

// A value of T or an error. An error result is made from a blfx::error.
// It is made from a value (as std::expected is) or implicitly from a
// blfx::error; there is no separate "unexpected" wrapper.
template <class T>
class result {
public:
  // A value, from anything T is constructible from (as std::expected).
  template <class U = T>
    requires(std::is_constructible_v<T, U> && !std::is_same_v<std::remove_cvref_t<U>, result> &&
             !std::is_same_v<std::remove_cvref_t<U>, blfx::error> &&
             !std::is_same_v<std::remove_cvref_t<U>, std::in_place_t>)
  explicit(!std::is_convertible_v<U, T>) result(U&& v) : v_(std::in_place_index<0>, std::forward<U>(v)) {}
  result(const blfx::error& e) : v_(std::in_place_index<1>, e) {}
  result(blfx::error&& e) : v_(std::in_place_index<1>, std::move(e)) {}

  result(const result&) = default;
  result(result&&) = default;
  ~result() = default;

  // Assignment as std::variant's, except that when T's constructor throws
  // after the old content was destroyed, the result holds
  // error{errc::invalid_state} (never nothing) and the exception propagates.
  result& operator=(const result& other)
    requires std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>
  {
    try {
      v_ = other.v_;
    } catch (...) {
      restore_after_throw();
      throw;
    }
    return *this;
  }
  // noexcept exactly when the moves of T and of blfx::error are (as
  // std::variant's assignment); only then is there nothing to restore, so a
  // noexcept assignment holds no rethrow.
  result& operator=(result&& other) noexcept(nothrow_move_assignable)
    requires std::is_move_constructible_v<T> && std::is_move_assignable_v<T>
  {
    if constexpr (nothrow_move_assignable) {
      v_ = std::move(other.v_);
    } else {
      try {
        v_ = std::move(other.v_);
      } catch (...) {
        restore_after_throw();
        throw;
      }
    }
    return *this;
  }

  bool has_value() const noexcept { return v_.index() == 0; }
  explicit operator bool() const noexcept { return has_value(); }

  // The value; throws blfx::exception holding the error when there is none.
  T& value() & {
    throw_if_error();
    return *std::get_if<0>(&v_);
  }
  const T& value() const& {
    throw_if_error();
    return *std::get_if<0>(&v_);
  }
  T&& value() && {
    throw_if_error();
    return std::move(*std::get_if<0>(&v_));
  }

  // The error. Calling it on a value throws std::bad_variant_access.
  blfx::error& error() & { return std::get<1>(v_); }
  const blfx::error& error() const& { return std::get<1>(v_); }
  blfx::error&& error() && { return std::get<1>(std::move(v_)); }

  template <class U>
  T value_or(U&& fallback) const& {
    return has_value() ? *std::get_if<0>(&v_) : static_cast<T>(std::forward<U>(fallback));
  }
  template <class U>
  T value_or(U&& fallback) && {
    return has_value() ? std::move(*std::get_if<0>(&v_)) : static_cast<T>(std::forward<U>(fallback));
  }

private:
  static constexpr bool nothrow_move_assignable =
      std::is_nothrow_move_constructible_v<T> && std::is_nothrow_move_assignable_v<T> &&
      std::is_nothrow_move_constructible_v<blfx::error> && std::is_nothrow_move_assignable_v<blfx::error>;

  void throw_if_error() const {
    if (!has_value()) {
      const blfx::error* const e = std::get_if<1>(&v_);
      throw exception(e != nullptr ? *e : detail::lost_by_exception());
    }
  }

  void restore_after_throw() noexcept {
    if (v_.valueless_by_exception()) {
      v_.template emplace<1>(detail::lost_by_exception());  // moves an empty error: cannot throw
    }
  }

  std::variant<T, blfx::error> v_;
};

// Success with no value, or an error.
template <>
class result<void> {
public:
  result() noexcept = default;
  result(const blfx::error& e) : v_(std::in_place_index<1>, e) {}
  result(blfx::error&& e) : v_(std::in_place_index<1>, std::move(e)) {}

  bool has_value() const noexcept { return v_.index() == 0; }
  explicit operator bool() const noexcept { return has_value(); }

  // Throws blfx::exception holding the error when there is one.
  void value() const {
    if (!has_value()) {
      // An error's copy and move constructors are the only ones that can
      // throw here, and std::variant keeps the old content when they do, so
      // the error is always there; checked all the same.
      const blfx::error* const e = std::get_if<1>(&v_);
      throw exception(e != nullptr ? *e : detail::lost_by_exception());
    }
  }

  // The error. Calling it on success throws std::bad_variant_access.
  blfx::error& error() & { return std::get<1>(v_); }
  const blfx::error& error() const& { return std::get<1>(v_); }
  blfx::error&& error() && { return std::get<1>(std::move(v_)); }

private:
  std::variant<std::monostate, blfx::error> v_;
};

#endif

namespace detail {
// A result<T> holding the error `e`, spelt the same for both result types
// (used by blfx's header templates).
template <class T>
result<T> error_result(blfx::error e) {
#if BLFX_RESULT_IS_STD_EXPECTED
  return std::unexpected<blfx::error>(std::move(e));
#else
  return result<T>(std::move(e));
#endif
}
}  // namespace detail

}  // namespace blfx

template <>
struct std::is_error_code_enum<blfx::errc> : std::true_type {};

#ifdef _MSC_VER
#pragma warning(pop)
#endif

#endif
