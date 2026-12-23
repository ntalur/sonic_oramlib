#pragma once

#include "sonic/omap/lbrouter/route.hpp"

namespace sn::omap::lbrouter {

namespace detail {

template <typename Key, std::size_t PayloadBytes>
inline routing_sort_key<Key> make_reassemble_sort_key(const typename state<Key, PayloadBytes>::routed_slot& slot
) noexcept {
  routing_sort_key<Key> key{};
  using unsigned_key = std::make_unsigned_t<Key>;

  const unsigned_key raw_key = static_cast<unsigned_key>(slot.item.key);
  const std::uint64_t io_tag = static_cast<std::uint64_t>(slot.io_tag & 0x1U);
  const std::uint64_t dummy_bit = slot.is_dummy ? 1ULL : 0ULL;
  const std::uint64_t key_field_high = static_cast<std::uint64_t>(raw_key >> 8U);
  const std::uint64_t key_field_low =
      (static_cast<std::uint64_t>(raw_key & 0xFFULL) << 2U) | (io_tag << 1U) | dummy_bit;

  key.high = key_field_high;
  key.low = key_field_low;
  return key;
}

template <typename Key, std::size_t PayloadBytes>
inline void prepare_reassemble_inputs(
    state<Key, PayloadBytes>& st,
    sn::util::span<
        const typename state<Key, PayloadBytes>::template maybe_dummy<typename state<Key, PayloadBytes>::request>>
        requests
) {
  sn_prof_zone("lbrouter.reassemble.prepare");
  const std::size_t response_slots = st.derived.output_slots;
  sn::util::log::ensure(
      response_slots + requests.size() == st.routing_slots.size(), "lbrouter.reassemble: routing buffer layout mismatch"
  );

  for (std::size_t ix = 0; ix < response_slots; ++ix) {
    st.routing_slots[ix].io_tag = k_slot_tag_response;
  }

  typename state<Key, PayloadBytes>::request dummy{};
  dummy.key = st.cfg.invalid_key;
  dummy.payload.fill(0);
  dummy.suboram_index = 0;
  dummy.is_write = false;

  for (std::size_t ix = 0; ix < requests.size(); ++ix) {
    const auto& src = requests[ix];
#if defined(ORAM_DEBUG)
    if (!src.is_dummy) {
      sn::util::log::ensure(src.value.suboram_index < st.cfg.suboram_count, "lbrouter: suboram index out of range");
      sn::util::log::ensure(src.value.key != st.cfg.invalid_key, "lbrouter: invalid key is reserved for dummy");
    }
#endif

    auto& dst = st.routing_slots[response_slots + ix];
    const sn::obliv::choice is_dummy(src.is_dummy);
    dst.item.suboram_index =
        sn::obliv::ct_select<std::uint32_t>(dummy.suboram_index, src.value.suboram_index, is_dummy.unwrap());
    dst.item.key = sn::obliv::ct_select<typename router_types<Key, PayloadBytes>::key_type>(
        dummy.key, src.value.key, is_dummy.unwrap()
    );
    sn::obliv::ct_select_words<PayloadBytes>(
        dst.item.payload.data(), dummy.payload.data(), src.value.payload.data(), is_dummy.unwrap()
    );
    const std::uint8_t selected_write = sn::obliv::ct_select<std::uint8_t>(
        static_cast<std::uint8_t>(dummy.is_write), static_cast<std::uint8_t>(src.value.is_write), is_dummy.unwrap()
    );
    dst.item.is_write = selected_write != 0U;
    dst.is_dummy = is_dummy.unwrap();
    dst.source_index = static_cast<std::uint32_t>(ix);
    dst.io_tag = k_slot_tag_request;
  }
}

template <typename Key, std::size_t PayloadBytes> inline void sort_reassemble_buffer(state<Key, PayloadBytes>& st) {
  sn_prof_zone("lbrouter.reassemble.sort");
  auto extractor = [](const typename state<Key, PayloadBytes>::routed_slot& slot) noexcept {
    return make_reassemble_sort_key<Key, PayloadBytes>(slot);
  };
  routing_key_compare<Key> comparator{};
  sn::sortshuffle::par::bitonic_sort<typename state<Key, PayloadBytes>::routed_slot>(
      st.routing_slots.data(), st.routing_slots.size(), st.workers, extractor, comparator
  );
}

template <typename Key, std::size_t PayloadBytes> inline void propagate_reassemble_data(state<Key, PayloadBytes>& st) {
  sn_prof_zone("lbrouter.reassemble.propagate");
  using key_type = typename router_types<Key, PayloadBytes>::key_type;

  key_type prev_key = st.cfg.invalid_key;
  typename router_types<Key, PayloadBytes>::payload_buffer prev_payload{};
  std::uint32_t prev_suboram = 0;
  std::uint8_t prev_is_write = 0;
  std::uint8_t prev_valid = 0;
  [[maybe_unused]] std::size_t request_count = 0;

  for (std::size_t ix = 0; ix < st.routing_slots.size(); ++ix) {
    auto& slot = st.routing_slots[ix];

    const sn::obliv::choice is_request(sn::obliv::ct_eq(slot.io_tag, k_slot_tag_request));
    const sn::obliv::choice is_response(!is_request);
    const sn::obliv::choice slot_real(!slot.is_dummy);
    const sn::obliv::choice real_response = is_response && slot_real;
    const sn::obliv::choice real_request = is_request && slot_real;

    const sn::obliv::choice prev_ready(prev_valid != 0U);
    const sn::obliv::choice key_match(sn::obliv::ct_eq(slot.item.key, prev_key));
    const sn::obliv::choice should_copy = real_request && prev_ready && key_match;

    slot.item.suboram_index =
        sn::obliv::ct_select<std::uint32_t>(prev_suboram, slot.item.suboram_index, should_copy.unwrap());
    slot.item.key = sn::obliv::ct_select<key_type>(prev_key, slot.item.key, should_copy.unwrap());
    sn::obliv::ct_select_words<PayloadBytes>(
        slot.item.payload.data(), prev_payload.data(), slot.item.payload.data(), should_copy.unwrap()
    );
    const std::uint8_t selected_write = sn::obliv::ct_select<std::uint8_t>(
        prev_is_write, static_cast<std::uint8_t>(slot.item.is_write), should_copy.unwrap()
    );
    slot.item.is_write = selected_write != 0U;

    st.compact_marks[ix] = static_cast<std::uint8_t>(sn::obliv::ct_select<std::uint8_t>(1U, 0U, is_request.unwrap()));
    request_count += sn::obliv::ct_select<std::size_t>(1U, 0U, is_request.unwrap());

    prev_key = sn::obliv::ct_select<key_type>(slot.item.key, prev_key, real_response.unwrap());
    sn::obliv::ct_select_words<PayloadBytes>(
        prev_payload.data(), slot.item.payload.data(), prev_payload.data(), real_response.unwrap()
    );
    prev_suboram = sn::obliv::ct_select<std::uint32_t>(slot.item.suboram_index, prev_suboram, real_response.unwrap());
    prev_is_write = sn::obliv::ct_select<std::uint8_t>(
        static_cast<std::uint8_t>(slot.item.is_write), prev_is_write, real_response.unwrap()
    );
    prev_valid = sn::obliv::ct_select<std::uint8_t>(1U, prev_valid, real_response.unwrap());
  }

#if defined(ORAM_DEBUG)
  sn::util::log::ensure(request_count == st.cfg.batch_size, "lbrouter.reassemble: request count mismatch");
#endif
}

template <typename Key, std::size_t PayloadBytes>
inline void compact_reassemble_requests(state<Key, PayloadBytes>& st) {
  sn_prof_zone("lbrouter.reassemble.compact");
  sn::sortshuffle::ser::orshuffle::orcompact(
      st.routing_slots.data(), st.routing_slots.size(), st.compact_marks.data(), st.compact_prefix.data()
  );
}

template <typename Key, std::size_t PayloadBytes> inline void sort_reassemble_by_source(state<Key, PayloadBytes>& st) {
  sn_prof_zone("lbrouter.reassemble.sort_source");
  auto extractor = [](const typename state<Key, PayloadBytes>::routed_slot& slot) noexcept {
    return static_cast<std::uint64_t>(slot.source_index);
  };
  auto comparator = [](const std::uint64_t lhs, const std::uint64_t rhs) noexcept {
    return sn::obliv::ct_lt(lhs, rhs);
  };
  sn::sortshuffle::par::bitonic_sort<typename state<Key, PayloadBytes>::routed_slot>(
      st.routing_slots.data(), st.cfg.batch_size, st.workers, extractor, comparator
  );
}

template <typename Key, std::size_t PayloadBytes>
inline void emit_reassemble_outputs(
    const state<Key, PayloadBytes>& st,
    sn::util::span<typename state<Key, PayloadBytes>::template maybe_dummy<typename state<Key, PayloadBytes>::request>>
        outputs
) {
  sn_prof_zone("lbrouter.reassemble.emit");
  for (std::size_t ix = 0; ix < outputs.size(); ++ix) {
    const auto& src = st.routing_slots[ix];
#if defined(ORAM_DEBUG)
    if (st.cfg.reassemble_source_order) {
      sn::util::log::ensure(src.source_index == ix, "lbrouter.reassemble: source ordering mismatch");
    }
    sn::util::log::ensure(src.io_tag == k_slot_tag_request, "lbrouter.reassemble: non-request slot leaked to output");
#endif
    auto& dst = outputs[ix];
    dst.is_dummy = src.is_dummy;
    dst.value = src.item;
  }
}

}

template <typename Key, std::size_t PayloadBytes>
inline void reassemble(
    state<Key, PayloadBytes>& st,
    sn::util::span<
        const typename state<Key, PayloadBytes>::template maybe_dummy<typename state<Key, PayloadBytes>::request>>
        requests,
    sn::util::span<typename state<Key, PayloadBytes>::template maybe_dummy<typename state<Key, PayloadBytes>::request>>
        outputs
) {
  sn_prof_zone("lbrouter.reassemble");
  sn::util::log::ensure(st.ready_bins, "lbrouter.reassemble: route must complete before reassembly");
  sn::util::log::ensure(requests.size() == st.cfg.batch_size, "lbrouter.reassemble: request size mismatch");
  sn::util::log::ensure(outputs.size() == st.cfg.batch_size, "lbrouter.reassemble: output size mismatch");

  detail::prepare_reassemble_inputs(st, requests);
  detail::sort_reassemble_buffer(st);
  detail::propagate_reassemble_data(st);
  detail::compact_reassemble_requests(st);
  if (st.cfg.reassemble_source_order) {
    detail::sort_reassemble_by_source(st);
  }
  detail::emit_reassemble_outputs(st, outputs);

  st.reassembled_count = outputs.size();
  st.ready_bins = false;
}

}
