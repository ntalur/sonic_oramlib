#pragma once

#include <atomic>
#include <cstdint>

#include "sonic/omap/pmchain/helpers.hpp"
#include "sonic/util/log.hpp"
#include "sonic/util/profiling.hpp"

namespace sn::omap::pmchain {

template <typename O2THClient, typename OramClient>
inline void perform_oram_access(
    state<O2THClient, OramClient>& st, std::size_t slot, typename state<O2THClient, OramClient>::worker_state& worker
) noexcept {
  const auto& entry = st.positions.results()[slot];
  const auto tuple = st.positions.previous(slot);
  auto data_buffer = st.request_buffer(slot);

  using oram_client_type = typename state<O2THClient, OramClient>::oram_client_type;
  typename oram_client_type::logical_access_request logical_req{};
  logical_req.address = static_cast<std::int64_t>(tuple.address);
  logical_req.counter = tuple.counter;
  logical_req.is_write = entry.value.is_write;
  logical_req.is_dummy = entry.is_dummy;
  logical_req.in = data_buffer;
  logical_req.out = data_buffer;
  st.oram.access(logical_req, worker.scratch);
}

template <typename O2THClient, typename OramClient> void initialize(state<O2THClient, OramClient>& st) {
  sn_prof_zone("pmchain.initialize");
  st.positions.initialize(st.posmap);
  st.oram.initialize();

  const std::uint64_t window = st.oram.options().disjoint_epoch_window;
  sn::util::log::ensure(window >= st.cfg.batch_size, "pmchain::client: disjoint epoch window < batch size");

  const auto& posmap_cfg = st.posmap.config_ref();
  const std::size_t build_capacity = posmap_cfg.block_count;
  sn::util::log::ensure(
      build_capacity == st.cfg.batch_size, "pmchain::client: posmap block count must equal batch size"
  );
  log_configuration(st, posmap_cfg, window);

  st.oram_buffers.assign(st.cfg.batch_size * st.cfg.oram_block_bytes, 0);

  initialize_worker_states(st);
  st.pending_flush = false;
  st.retrieval_ready = false;

  const std::size_t available = st.access_team.logical_threads();
  const std::size_t req_oram_workers = state<O2THClient, OramClient>::resolve_oram_parallelism(st.cfg, available);
  sn::util::log::ensure(req_oram_workers > 0, "pmchain::initialize: oram_parallelism must be positive");
}

template <typename O2THClient, typename OramClient>
void populate_requests(
    state<O2THClient, OramClient>& st, sn::util::span<const typename state<O2THClient, OramClient>::operation> ops
) {
  sn_prof_zone("pmchain.populate_requests");
  sn::util::log::ensure(!st.pending_flush, "pmchain::client: flush_pending must precede next batch");
  sn::util::log::ensure(ops.size() == st.cfg.batch_size, "pmchain::client: operation count mismatch");
  for (std::size_t ix = 0; ix < st.cfg.batch_size; ++ix) {
    const auto& op = ops[ix];
    st.positions.set_request(ix, op);
#if defined(ORAM_DEBUG)
    sn::util::log::ensure(op.key < st.cfg.block_count, "pmchain::client: key out of range");
#endif
  }
  st.retrieval_ready = false;
}

template <typename O2THClient, typename OramClient> void execute_o2th_chains(state<O2THClient, OramClient>& st) {
  sn_prof_zone("pmchain.execute_o2th_chains");
  sn::util::log::ensure(!st.pending_flush, "pmchain::client: flush_pending must precede next batch");
  st.positions.advance(st.posmap);
  st.retrieval_ready = true;
}

template <typename O2THClient, typename OramClient> void sort_o2th_chains(state<O2THClient, OramClient>& st) {
  sn_prof_zone("pmchain.sort_o2th_chains");
  sn::util::log::ensure(st.retrieval_ready, "pmchain::client: o2th chains must run before sort");
  sn::util::log::ensure(!st.pending_flush, "pmchain::client: flush_pending must precede next batch");
  st.positions.restore_order(st.access_team);
}

template <typename O2THClient, typename OramClient> void execute_oram_queries(state<O2THClient, OramClient>& st) {
  sn_prof_zone("pmchain.execute_oram_queries");
  sn::util::log::ensure(st.retrieval_ready, "pmchain::client: o2th chains must run before oram queries");
  sn::util::log::ensure(!st.pending_flush, "pmchain::client: flush_pending must precede next batch");
  const std::size_t op_count = st.cfg.batch_size;
#if defined(ORAM_DEBUG)
  st.log.trcf("pmchain.execute_oram_queries: count=%zu", op_count);
#endif

  std::atomic<std::size_t> next_slot{0};

  st.oram_team.parallel_work([&st, &next_slot, op_count](std::size_t logical_worker, std::size_t) noexcept {
    auto& worker = st.worker_states[logical_worker];
    while (true) {
      const std::size_t slot = next_slot.fetch_add(1, std::memory_order_relaxed);
      if (slot >= op_count) {
        break;
      }
      perform_oram_access<O2THClient, OramClient>(st, slot, worker);
    }
  });

  st.pending_flush = true;
}

template <typename O2THClient, typename OramClient> void flush_pending(state<O2THClient, OramClient>& st) {
  sn_prof_zone("pmchain.flush_pending");
  // no flush pending
  if (!st.pending_flush) {
    return;
  }

  if (st.cfg.drop_epoch) {
    if constexpr (requires(OramClient& oram) { oram.drop_epoch(); }) {
      st.oram.drop_epoch();
    } else {
      sn::util::log::fail("pmchain.flush_pending: drop_epoch requested but oram client does not support drop_epoch()");
    }
  } else {
    st.oram.flush_epoch();
  }
  st.pending_flush = false;
}

template <typename O2THClient, typename OramClient> void shutdown(state<O2THClient, OramClient>&) {}

template <typename O2THClient, typename OramClient>
[[nodiscard]] sn::util::span<
    typename state<O2THClient, OramClient>::template maybe_dummy<typename state<O2THClient, OramClient>::req_type>>
retrieved_requests(state<O2THClient, OramClient>& st) {
  sn::util::log::ensure(st.retrieval_ready, "pmchain::client: retrieve results not available");
  return st.positions.results();
}

template <typename O2THClient, typename OramClient>
[[nodiscard]] sn::util::span<const typename state<O2THClient, OramClient>::template maybe_dummy<
    typename state<O2THClient, OramClient>::req_type>>
retrieved_requests(const state<O2THClient, OramClient>& st) {
  sn::util::log::ensure(st.retrieval_ready, "pmchain::client: retrieve results not available");
  return st.positions.results();
}

} // namespace sn::omap::pmchain
