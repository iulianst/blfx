// The lock of the C interface's handles (handle_lock.hpp).
#include "handle_lock.hpp"

#include "handle_lock_wait.hpp"

namespace blfx::detail::cabi {

template class basic_handle_lock<handle_lock_policy>;

}  // namespace blfx::detail::cabi
