// A replaced global operator new for the allocation tests: it records the
// allocations made inside a window, can make a chosen allocation fail, and
// fills every allocation it serves with 0xA5 bytes before returning it.
//
// Linked only into blfx_alloc_tests, which is built against a static,
// unsanitized blfx (a sanitizer runtime brings its own operator new, and a
// replacement in the test executable does not reach a shared library's).
// Only allocations through operator new are seen, not malloc: blfx sizes its
// buffers through operator new[] (its scratch buffers) and standard
// containers, and gives zlib an allocator that calls the nothrow operator
// new (a failure there is an injected Z_MEM_ERROR).
#ifndef BLFX_TESTS_SUPPORT_COUNTING_NEW_HPP
#define BLFX_TESTS_SUPPORT_COUNTING_NEW_HPP

#include <cstddef>
#include <cstdint>

namespace blfx::test::counting_new {

struct stats {
  std::size_t largest = 0;   // the largest single request in the window
  std::uint64_t count = 0;   // allocations made in the window
  std::int64_t live = 0;     // allocations minus deallocations in the window
  std::uint64_t total = 0;   // bytes requested by the allocations in the window
  // The same counts for the array form (operator new[]) alone, the form
  // blfx's buffers and the C interface's part blocks come through (standard
  // containers use the plain form).
  std::uint64_t array_count = 0;
  std::int64_t array_live = 0;
  std::uint64_t array_total = 0;
};

// Starts a window: zeroes the counters and starts recording.
void reset() noexcept;
// Ends the window and returns what it recorded.
stats snapshot() noexcept;

// Lets `n` more allocations succeed and makes the one after them throw
// std::bad_alloc; -1 makes none fail.
void fail_after(int n) noexcept;
// How many allocations were made to fail so far.
int injected_failures() noexcept;
// How many of them came through the scalar nothrow operator new, the form
// blfx's zlib allocator uses (and nothing else in blfx): failures injected
// into zlib.
int injected_nothrow_failures() noexcept;
// Allocations of exactly `n` bytes are neither counted by fail_after nor
// made to fail (0: none is exempt). For MSVC's debug library, whose noexcept
// string move constructor allocates an iterator-debugging proxy: failing
// that allocation terminates the process, whatever the code under test does.
void never_fail_size(std::size_t n) noexcept;
// How many requests of the exempt size came through operator new[] or a
// nothrow operator new since the last never_fail_size() call. MSVC's proxy
// comes through the plain operator new (std::allocator); blfx's file-sized
// buffers come through the other forms (its scratch buffers through
// new[], zlib's state and window through nothrow new), so a hit here is a
// blfx buffer whose failure the exemption hid.
std::uint64_t exempt_hits_outside_plain_new() noexcept;

}  // namespace blfx::test::counting_new

#endif
