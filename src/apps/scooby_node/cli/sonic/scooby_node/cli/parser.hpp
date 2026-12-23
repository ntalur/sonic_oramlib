#pragma once

#include <cstddef>
#include <cstdint>

#include "sonic/scooby_node/types/intents.hpp"
#include "sonic/threads/tuning.hpp"

namespace sn::scooby::cli {

constexpr std::size_t k_default_recv_slots = 4;
constexpr std::size_t k_default_recv_slot_bytes = 256ull * 1024ull * 1024ull;

struct parse_result {
  bool success{false};
  bool show_help{false};
  std::uint32_t verbosity{0};
  sn::threads::thread_policy thread_policy{};
  std::size_t recv_slots{k_default_recv_slots};
  std::size_t recv_slot_bytes{k_default_recv_slot_bytes};
  types::command_intent intent{};
};

parse_result parse_command_line(int argc, const char** argv);
void apply_logging_preferences(const parse_result& result);

}
