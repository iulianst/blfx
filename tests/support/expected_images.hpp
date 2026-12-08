// The expected disk images of the variable-length objects (tests only):
// one description per type, written by hand from the measured layouts and
// the disk form of format-notes §11 (never from blfx's layout tables), and
// one function per type returning its image for the distinct-value scheme
// of variable_object_checks.hpp: member k holds pattern_byte(k, i), a length
// member its part's length, the Ethernet structure length (types 120 to
// 123) the 30 the encoders write; parts of 3, 5 and 7 bytes (code units for
// the test structure; 8 bytes for type 83's records) holding
// 0xA0 + 0x10 * j + i; gap and pointer-slot bytes zero; the header the
// checks' fixed values. The typed codecs' tests and the C interface's write
// tests both compare with these images.
//
// A description gives the image's type number, where its fixed part ends
// (`start`), its part count, its gap bytes, its header version and +20
// word when not the defaults, its unit and exact fit for wide text, its
// part sizes when not 3, 5 and 7, and its members' offsets and widths
// (`members()`; a length member names its part).
#ifndef BLFX_TESTS_SUPPORT_EXPECTED_IMAGES_HPP
#define BLFX_TESTS_SUPPORT_EXPECTED_IMAGES_HPP

#include "../unit/variable_object_checks.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace blfx_expected_images {

using blfx_variable_checks::var_member;

// ---------------------------------------------------------------------------
// The variable-length general objects (CAN_and_General §3.14, §3.15, §3.17,
// §3.19, §3.21 to §3.24; format-notes §12.1).

struct environment_variable_image {
  static constexpr std::uint32_t number = 8;  // a string variable
  static constexpr std::size_t start = 48;
  static constexpr std::size_t part_count = 2;
  static constexpr std::size_t gap_bytes = 8;  // 40..47, the two pointer slots
  static std::vector<var_member> members() { return {{32, 4, 0}, {36, 4, 1}}; }
};

struct app_text_image {
  static constexpr std::uint32_t number = 65;
  static constexpr std::size_t start = 48;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 44..47, the pointer slot
  static std::vector<var_member> members() { return {{32, 4}, {36, 4}, {40, 4, 0}}; }
};

struct system_variable_image {
  static constexpr std::uint32_t number = 72;
  static constexpr std::size_t start = 64;
  static constexpr std::size_t part_count = 2;
  static constexpr std::size_t gap_bytes = 8;  // 56..63, the two pointer slots
  static std::vector<var_member> members() { return {{32, 4}, {36, 4}, {40, 8}, {48, 4, 0}, {52, 4, 1}}; }
};

struct event_comment_image {
  static constexpr std::uint32_t number = 92;
  static constexpr std::size_t start = 48;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 8;  // 40..43 the pointer slot, 44..47 tail padding
  static std::vector<var_member> members() { return {{32, 4}, {36, 4, 0}}; }
};

struct wlan_frame_image {
  static constexpr std::uint32_t number = 93;
  static constexpr std::size_t start = 48;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 44..47, the pointer slot
  static std::vector<var_member> members() {
    return {{32, 2}, {34, 2}, {36, 1}, {37, 1}, {38, 2}, {40, 2}, {42, 2, 0}};
  }
};

struct global_marker_image {
  static constexpr std::uint32_t number = 96;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 3;
  static constexpr std::size_t gap_bytes = 15;  // 45..47 alignment, 60..71 the three pointer slots
  static std::vector<var_member> members() {
    return {{32, 4}, {36, 4}, {40, 4}, {44, 1}, {48, 4, 0}, {52, 4, 1}, {56, 4, 2}};
  }
};

struct afdx_frame_image {
  static constexpr std::uint32_t number = 97;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 9;  // 55, 58..59, 66..67 alignment, 68..71 the pointer slot
  static std::vector<var_member> members() {
    return {{32, 6}, {38, 2}, {40, 6}, {46, 2}, {48, 2}, {50, 2},
            {52, 2}, {54, 1}, {56, 2}, {60, 4}, {64, 2, 0}};
  }
};

struct trigger_condition_image {
  static constexpr std::uint32_t number = 128;
  static constexpr std::size_t start = 44;
  static constexpr std::size_t part_count = 2;
  static constexpr std::uint16_t header_version = 3;
  static constexpr std::uint16_t word20 = 12;  // the static part's size
  static std::vector<var_member> members() { return {{32, 4}, {36, 4, 0}, {40, 4, 1}}; }
};

// The CAN XL objects (CAN_and_General §3.39, §3.40, 2026 edition): the
// version-3 header with the static part's size at +20, the static part as
// the fixed part, one data part; each bit timing block one 16-byte member.

struct can_xl_channel_frame_image {
  static constexpr std::uint32_t number = 139;
  static constexpr std::size_t start = 136;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 8;  // 35, 42..43, 49, 59, 65..67
  static constexpr std::uint16_t header_version = 3;
  static constexpr std::uint16_t word20 = 104;  // the static part's size
  static std::vector<var_member> members() {
    return {{32, 1}, {33, 1}, {34, 1}, {36, 4}, {40, 2}, {44, 4}, {48, 1},  {50, 2},   {52, 2, 0}, {54, 2}, {56, 2},
            {58, 1}, {60, 4}, {64, 1}, {68, 4}, {72, 4}, {76, 4}, {80, 4}, {84, 4}, {88, 16}, {104, 16}, {120, 16}};
  }
};

struct can_xl_channel_error_frame_image {
  static constexpr std::uint32_t number = 140;
  static constexpr std::size_t start = 144;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 10;  // 33..35, 67, 78..79, 92..95
  static constexpr std::uint16_t header_version = 3;
  static constexpr std::uint16_t word20 = 112;  // the static part's size
  static std::vector<var_member> members() {
    return {{32, 1}, {36, 4},    {40, 2}, {42, 2}, {44, 4}, {48, 4}, {52, 4}, {56, 1},  {57, 1},   {58, 2},   {60, 2, 0}, {62, 2},
            {64, 2}, {66, 1},    {68, 4}, {72, 4}, {76, 1}, {77, 1}, {80, 4}, {84, 4},  {88, 4},   {96, 16},  {112, 16},  {128, 16}};
  }
};

// ---------------------------------------------------------------------------
// The test structure (CAN_and_General §3.34; format-notes §12.1, §14): its
// lengths count 2-byte units.

struct test_structure_image {
  static constexpr std::uint32_t number = 118;
  static constexpr std::size_t start = 60;
  static constexpr std::size_t part_count = 3;
  static constexpr std::size_t gap_bytes = 2;  // 38..39
  static constexpr std::size_t unit = 2;
  static constexpr bool exact_fit = true;
  static std::vector<var_member> members() {
    return {{32, 4}, {36, 2}, {40, 4}, {44, 2}, {46, 2}, {48, 4, 0}, {52, 4, 1}, {56, 4, 2}};
  }
};

// ---------------------------------------------------------------------------
// The variable-length Ethernet objects (Ethernet §3.1, §3.5 to §3.9;
// format-notes §12.2).

struct ethernet_frame_image {
  static constexpr std::uint32_t number = 71;
  static constexpr std::size_t start = 64;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 8;  // 56..59 the pointer slot, 60..63 tail padding
  static std::vector<var_member> members() {
    return {{32, 6}, {38, 2}, {40, 6}, {46, 2}, {48, 2}, {50, 2}, {52, 2}, {54, 2, 0}};
  }
};

struct ethernet_rx_error_image {
  static constexpr std::uint32_t number = 102;
  static constexpr std::size_t start = 52;
  static constexpr std::size_t part_count = 1;
  static std::vector<var_member> members() {
    return {{32, 2}, {34, 2}, {36, 2}, {38, 2}, {40, 4}, {44, 2, 0}, {46, 2}, {48, 4}};
  }
};

template <std::uint32_t Number>
struct frame_ex_image {
  static constexpr std::uint32_t number = Number;
  static constexpr std::size_t start = 64;
  static constexpr std::size_t part_count = 1;
  static std::vector<var_member> members() {
    return {{32, 2, -1, 30}, {34, 2}, {36, 2}, {38, 2}, {40, 8}, {48, 4}, {52, 2}, {54, 2, 0}, {56, 4}, {60, 4}};
  }
};

// ---------------------------------------------------------------------------
// Type 32, the MOST packet (MOST §3.6 prints no member table; the members by
// position, format-notes §12.7): version-1 header, fixed part 64 (the 32-bit
// structure), 47 and 53..55 alignment gaps, 60..63 the pointer slot. blfx has
// no typed form for it; the C interface's write converts it.

struct most_pkt_image {
  static constexpr std::uint32_t number = 32;
  static constexpr std::size_t start = 64;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 8;  // 47, 53..55 alignment, 60..63 the pointer slot
  static std::vector<var_member> members() {
    return {{32, 2}, {34, 1}, {35, 1}, {36, 4}, {40, 4}, {44, 1}, {45, 1}, {46, 1}, {48, 2}, {50, 1}, {51, 1},
            {52, 1}, {56, 4, 0}};
  }
};

// ---------------------------------------------------------------------------
// The variable-length MOST objects (MOST §3.7, §3.16, §3.18 to §3.23, §3.25
// to §3.27; format-notes §12.5), version-2 header.

struct most_pkt2_image {
  static constexpr std::uint32_t number = 33;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 8;  // 55, 61..63 alignment, 68..71 the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 1}, {53, 1}, {54, 1}, {56, 2}, {58, 1}, {59, 1},
            {60, 1}, {64, 4, 0}};
  }
};

struct most_alloc_tab_image {
  static constexpr std::uint32_t number = 69;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 48;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 44..47, the pointer slot
  static std::vector<var_member> members() { return {{40, 2}, {42, 2, 0}}; }
};

struct most150_message_image {
  static constexpr std::uint32_t number = 76;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 68..71, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 1}, {53, 1}, {54, 1}, {55, 1}, {56, 4}, {60, 1},
            {61, 1}, {62, 1}, {63, 1}, {64, 4, 0}};
  }
};

struct most150_pkt_image {
  static constexpr std::uint32_t number = 77;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 68..71, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 1}, {53, 1}, {54, 1}, {55, 1}, {56, 4}, {60, 1},
            {61, 1}, {62, 1}, {63, 1}, {64, 4, 0}};
  }
};

struct most_ethernet_pkt_image {
  static constexpr std::uint32_t number = 78;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 88;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 12;  // 44..47 alignment, 80..83 the pointer slot, 84..87 tail padding
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {48, 8}, {56, 8}, {64, 1}, {65, 1}, {66, 1}, {67, 1}, {68, 4}, {72, 1},
            {73, 1}, {74, 2}, {76, 4, 0}};
  }
};

struct most150_message_fragment_image {
  static constexpr std::uint32_t number = 79;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 80;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 76..79, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 4}, {56, 1}, {57, 1}, {58, 1}, {59, 1}, {60, 4},
            {64, 4}, {68, 4}, {72, 4, 0}};
  }
};

struct most150_pkt_fragment_image {
  static constexpr std::uint32_t number = 80;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 80;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 76..79, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 4}, {56, 1}, {57, 1}, {58, 1}, {59, 1}, {60, 4},
            {64, 4}, {68, 4}, {72, 4, 0}};
  }
};

struct most_ethernet_pkt_fragment_image {
  static constexpr std::uint32_t number = 81;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 88;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 84..87, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 8}, {56, 8}, {64, 1}, {65, 1}, {66, 2}, {68, 4}, {72, 4},
            {76, 4}, {80, 4, 0}};
  }
};

struct most150_alloc_tab_image {
  static constexpr std::uint32_t number = 83;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 56;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 8;  // 48..51 the pointer slot, 52..55 tail padding
  // Whole 4-byte records (MOST §3.25), so the hand image is not malformed.
  static std::vector<std::size_t> part_sizes() { return {8}; }
  static std::vector<var_member> members() { return {{40, 2}, {42, 2}, {44, 2}, {46, 2, 0}}; }
};

struct most50_message_image {
  static constexpr std::uint32_t number = 84;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 68..71, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 1}, {53, 1}, {54, 1}, {55, 1}, {56, 4}, {60, 1},
            {61, 1}, {62, 1}, {63, 1}, {64, 4, 0}};
  }
};

struct most50_pkt_image {
  static constexpr std::uint32_t number = 85;
  static constexpr std::uint16_t header_version = 2;
  static constexpr std::size_t start = 72;
  static constexpr std::size_t part_count = 1;
  static constexpr std::size_t gap_bytes = 4;  // 68..71, the pointer slot
  static std::vector<var_member> members() {
    return {{40, 2}, {42, 1}, {43, 1}, {44, 4}, {48, 4}, {52, 1}, {53, 1}, {54, 1}, {55, 1}, {56, 4}, {60, 1},
            {61, 1}, {62, 1}, {63, 1}, {64, 4, 0}};
  }
};

// ---------------------------------------------------------------------------
// The diagnostic request interpretation (TPDiag §3.1; format-notes §12.6).

struct diag_request_interpretation_image {
  static constexpr std::uint32_t number = 119;
  static constexpr std::size_t start = 56;
  static constexpr std::size_t part_count = 3;
  static std::vector<var_member> members() {
    return {{32, 4}, {36, 4}, {40, 4}, {44, 4, 0}, {48, 4, 1}, {52, 4, 2}};
  }
};

// ---------------------------------------------------------------------------
// The images, one function per type; `number` may be another of the type's
// numbers (types 6 to 9, 120 to 123).

template <class I>
std::vector<std::byte> image_of(std::uint32_t number) {
  return blfx_variable_checks::var_image<I>(blfx_variable_checks::default_parts<I>(), {}, number);
}

inline std::vector<std::byte> environment_variable_bytes(std::uint32_t number = environment_variable_image::number) {
  return image_of<environment_variable_image>(number);
}

inline std::vector<std::byte> app_text_bytes(std::uint32_t number = app_text_image::number) {
  return image_of<app_text_image>(number);
}

inline std::vector<std::byte> system_variable_bytes(std::uint32_t number = system_variable_image::number) {
  return image_of<system_variable_image>(number);
}

inline std::vector<std::byte> event_comment_bytes(std::uint32_t number = event_comment_image::number) {
  return image_of<event_comment_image>(number);
}

inline std::vector<std::byte> wlan_frame_bytes(std::uint32_t number = wlan_frame_image::number) {
  return image_of<wlan_frame_image>(number);
}

inline std::vector<std::byte> global_marker_bytes(std::uint32_t number = global_marker_image::number) {
  return image_of<global_marker_image>(number);
}

inline std::vector<std::byte> afdx_frame_bytes(std::uint32_t number = afdx_frame_image::number) {
  return image_of<afdx_frame_image>(number);
}

inline std::vector<std::byte> trigger_condition_bytes(std::uint32_t number = trigger_condition_image::number) {
  return image_of<trigger_condition_image>(number);
}

inline std::vector<std::byte> can_xl_channel_frame_bytes() { return image_of<can_xl_channel_frame_image>(139); }

inline std::vector<std::byte> can_xl_channel_error_frame_bytes() {
  return image_of<can_xl_channel_error_frame_image>(140);
}

inline std::vector<std::byte> test_structure_bytes(std::uint32_t number = test_structure_image::number) {
  return image_of<test_structure_image>(number);
}

inline std::vector<std::byte> ethernet_frame_bytes(std::uint32_t number = ethernet_frame_image::number) {
  return image_of<ethernet_frame_image>(number);
}

inline std::vector<std::byte> ethernet_rx_error_bytes(std::uint32_t number = ethernet_rx_error_image::number) {
  return image_of<ethernet_rx_error_image>(number);
}

inline std::vector<std::byte> frame_ex_bytes(std::uint32_t number) { return image_of<frame_ex_image<120>>(number); }

inline std::vector<std::byte> most_pkt_bytes(std::uint32_t number = most_pkt_image::number) {
  return image_of<most_pkt_image>(number);
}

inline std::vector<std::byte> most_pkt2_bytes(std::uint32_t number = most_pkt2_image::number) {
  return image_of<most_pkt2_image>(number);
}

inline std::vector<std::byte> most_alloc_tab_bytes(std::uint32_t number = most_alloc_tab_image::number) {
  return image_of<most_alloc_tab_image>(number);
}

inline std::vector<std::byte> most150_message_bytes(std::uint32_t number = most150_message_image::number) {
  return image_of<most150_message_image>(number);
}

inline std::vector<std::byte> most150_pkt_bytes(std::uint32_t number = most150_pkt_image::number) {
  return image_of<most150_pkt_image>(number);
}

inline std::vector<std::byte> most_ethernet_pkt_bytes(std::uint32_t number = most_ethernet_pkt_image::number) {
  return image_of<most_ethernet_pkt_image>(number);
}

inline std::vector<std::byte> most150_message_fragment_bytes(
    std::uint32_t number = most150_message_fragment_image::number) {
  return image_of<most150_message_fragment_image>(number);
}

inline std::vector<std::byte> most150_pkt_fragment_bytes(std::uint32_t number = most150_pkt_fragment_image::number) {
  return image_of<most150_pkt_fragment_image>(number);
}

inline std::vector<std::byte> most_ethernet_pkt_fragment_bytes(
    std::uint32_t number = most_ethernet_pkt_fragment_image::number) {
  return image_of<most_ethernet_pkt_fragment_image>(number);
}

inline std::vector<std::byte> most150_alloc_tab_bytes(std::uint32_t number = most150_alloc_tab_image::number) {
  return image_of<most150_alloc_tab_image>(number);
}

inline std::vector<std::byte> most50_message_bytes(std::uint32_t number = most50_message_image::number) {
  return image_of<most50_message_image>(number);
}

inline std::vector<std::byte> most50_pkt_bytes(std::uint32_t number = most50_pkt_image::number) {
  return image_of<most50_pkt_image>(number);
}

inline std::vector<std::byte> diag_request_interpretation_bytes(
    std::uint32_t number = diag_request_interpretation_image::number) {
  return image_of<diag_request_interpretation_image>(number);
}
}  // namespace blfx_expected_images

#endif
