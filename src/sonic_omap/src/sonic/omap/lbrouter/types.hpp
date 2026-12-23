#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>

#include "sonic/omap/detail/block_data_buffer.hpp"
#include "sonic/omap/util/maybe_dummy.hpp"

namespace sn::omap::lbrouter {

inline constexpr std::uint8_t k_slot_tag_response = 0U;
inline constexpr std::uint8_t k_slot_tag_request = 1U;

template <typename Key, std::size_t PayloadBytes> struct router_types {
  static_assert(std::is_integral_v<Key>, "lbrouter requires an integral key type");
  static_assert(PayloadBytes > 0, "lbrouter payload size must be positive");
  static_assert(PayloadBytes % alignof(std::uint64_t) == 0, "lbrouter payload size must align to 64-bit words");

  using key_type = Key;
  static constexpr std::size_t payload_bytes = PayloadBytes;
  using payload_buffer = detail::block_data_buffer<payload_bytes>;

  struct config {
    std::size_t batch_size = 0;
    std::size_t suboram_count = 0;
    double security_parameter_lambda = 40.0;
    key_type invalid_key = invalid_key_value();
    bool reassemble_source_order = true;
  };

  struct derived_config {
    std::size_t bin_capacity = 0;
    std::size_t output_slots = 0;
    std::size_t routing_capacity = 0;
    std::size_t filler_offset = 0;
  };

  template <typename T> using maybe_dummy = sn::omap::util::maybe_dummy<T>;

  struct request {
    key_type key = invalid_key_value();
    payload_buffer payload{};
    std::uint32_t suboram_index = 0;
    bool is_write = false;
  };

  struct routed_slot {
    request item{};
    std::uint32_t source_index = 0;
    bool is_dummy = true;
    std::uint8_t io_tag = 0;
  };

  static constexpr key_type invalid_key_value() noexcept { return std::numeric_limits<key_type>::max(); }
};

}
