// Host byte order. blfx reads and writes BLF's little-endian fields in place,
// so it supports little-endian hosts only.
#ifndef BLFX_ENDIAN_HPP
#define BLFX_ENDIAN_HPP

#include <bit>

static_assert(std::endian::native == std::endian::little, "blfx supports little-endian hosts only");

#endif
