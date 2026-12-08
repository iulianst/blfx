// blfx's own C functions (blfx/blfx_ext.h). They validate their handle
// exactly as the binlog-compatible functions do (entry_call.hpp): a value
// the handle registry does not hold, a closed handle, a handle of the wrong
// kind and a call from a seek's progress callback are refused with 0,
// without anything being dereferenced; every exception is caught.
#include <blfx/blfx_ext.h>

#include "entry_call.hpp"

#include <blfx/writer.hpp>

int BLFX_CALL blfx_set_sync_on_close(BLHANDLE handle, int on) {
  using blfx::detail::cabi::handle_entry;
  using blfx::detail::cabi::handle_kind;
  return blfx::detail::cabi::with_entry(handle, handle_kind::writer, [&](handle_entry& e) {
    return e.write->set_sync_on_close(on != 0).has_value();
  });
}
