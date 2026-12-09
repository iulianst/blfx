// The comment attributes a writer keeps until close(), and those a C read
// handle is given (internal; docs/format-notes.md §15, §18).
//
// One entry per name, keyed by detail::attribute_key() of the name as
// stored, so that the store's order is the order the reader lists a file's
// attributes in (ascending UTF-16 code units of the name) and a set of a
// name already stored replaces its value. Each entry is a comment_attribute
// holding the name and the value as written to the file (`width` bytes per
// unit, no terminator), never malformed.
#ifndef BLFX_SRC_API_ATTRIBUTE_STORE_HPP
#define BLFX_SRC_API_ATTRIBUTE_STORE_HPP

#include <blfx/reader.hpp>

#include <functional>
#include <map>
#include <string>

namespace blfx::detail {

using attribute_store = std::map<std::u16string, comment_attribute, std::less<>>;

}  // namespace blfx::detail

#endif
