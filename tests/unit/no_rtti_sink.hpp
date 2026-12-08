// A caller's byte sink compiled without RTTI (no_rtti_sink.cpp is built with
// -fno-rtti, /GR- on MSVC): its vtable carries no type information, so a
// dynamic_cast on it inside blfx would be undefined (and crashes in
// practice). Tests only.
#ifndef BLFX_TESTS_UNIT_NO_RTTI_SINK_HPP
#define BLFX_TESTS_UNIT_NO_RTTI_SINK_HPP

#include <blfx/io.hpp>

#include <memory>

namespace blfx::test {

struct no_rtti_state {
  int writes = 0;
  int rewrites = 0;
  int flushes = 0;
  unsigned long long size = 0;
};

// A sink that counts its calls in `state` (which must outlive it) and keeps
// only the byte count.
std::unique_ptr<blfx::byte_sink> make_no_rtti_sink(no_rtti_state& state);

}  // namespace blfx::test

#endif
