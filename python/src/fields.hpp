// The words typed_table.hpp is written in, and the channel rule.
#ifndef BLFX_PYTHON_FIELDS_HPP
#define BLFX_PYTHON_FIELDS_HPP

#include <blfx/blfx.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <tuple>
#include <type_traits>

namespace blfx_py {

// One attribute: how to read it from its struct (a pointer to member or a
// function of the struct) and its name. A helper is computed from the
// members, so to_dict() and repr() leave it out.
template <auto Read>
struct member {
  static constexpr auto read = Read;
  static constexpr bool is_helper = false;
  const char* name;
};
template <auto Read>
struct helper {
  static constexpr auto read = Read;
  static constexpr bool is_helper = true;
  const char* name;
};

template <class T>
struct record;  // a plain struct handed out as a named tuple: name, members
template <class T>
struct typed;  // a typed struct with a class of its own: name, members

struct enumerator {
  const char* name;
  long long value;
};

template <class List>
struct list_size;
template <class... Ts>
struct list_size<blfx::detail::type_list<Ts...>> : std::integral_constant<std::size_t, sizeof...(Ts)> {};

// The place of T in a type_list.
template <class T, class List>
struct index_of;
template <class T, class... Rest>
struct index_of<T, blfx::detail::type_list<T, Rest...>> : std::integral_constant<std::size_t, 0> {};
template <class T, class First, class... Rest>
struct index_of<T, blfx::detail::type_list<First, Rest...>>
    : std::integral_constant<std::size_t, 1 + index_of<T, blfx::detail::type_list<Rest...>>::value> {};

// The LIN event structures nest one another; the innermost holds the channel.
inline std::uint16_t event_channel(const blfx::lin_bus_event& e) noexcept { return e.channel; }
inline std::uint16_t event_channel(const blfx::lin_synch_field_event& e) noexcept {
  return event_channel(e.lin_bus_event);
}
inline std::uint16_t event_channel(const blfx::lin_message_descriptor& e) noexcept {
  return event_channel(e.lin_synch_field_event);
}
inline std::uint16_t event_channel(const blfx::lin_databyte_timestamp_event& e) noexcept {
  return event_channel(e.lin_msg_descr_event);
}
template <class Event>
std::optional<std::uint32_t> event_channel(const std::optional<Event>& e) noexcept {
  return e ? std::optional<std::uint32_t>(event_channel(*e)) : std::nullopt;
}

// The channel of a typed struct: its own member, or that of the event
// structure it holds; void for a struct without one.
template <class T>
auto channel_of(const T& s) noexcept {
  if constexpr (requires { s.channel; }) {
    return s.channel ? std::optional<std::uint32_t>(*s.channel) : std::nullopt;
  } else if constexpr (requires { event_channel(s.lin_bus_event); }) {
    return event_channel(s.lin_bus_event);
  } else if constexpr (requires { event_channel(s.lin_synch_field_event); }) {
    return event_channel(s.lin_synch_field_event);
  } else if constexpr (requires { event_channel(s.lin_msg_descr_event); }) {
    return event_channel(s.lin_msg_descr_event);
  } else if constexpr (requires { event_channel(s.lin_timestamp_event); }) {
    return event_channel(s.lin_timestamp_event);
  }
}
template <class T>
inline constexpr bool has_channel = !std::is_void_v<decltype(channel_of(std::declval<const T&>()))>;

}  // namespace blfx_py

#endif
