#include "sonic/scooby_node/cli/parser.hpp"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <string>

#include "sonic/scooby_node/types/intents.hpp"
#include "sonic/util/cli/thread_options.hpp"
#include "sonic/util/ext/args.hpp"
#include "sonic/util/log.hpp"

namespace sn::scooby::cli {
namespace {

std::string lower_token(std::string token) {
  std::transform(token.begin(), token.end(), token.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return token;
}

types::scooby_omap_backend parse_backend(const std::string& value) {
  const auto lowered = lower_token(value);
  if (lowered == "o2th") {
    return types::scooby_omap_backend::o2th;
  }
  if (lowered == "pmchain") {
    return types::scooby_omap_backend::pmchain;
  }
  throw args::Error("unknown backend");
}

void configure_scooby_omap(args::Subparser& subparser, types::command_intent& intent) {
  const types::scooby_omap_intent defaults;
  args::HelpFlag help_flag(subparser, "help", "help", {'h', "help"});
  args::ValueFlag<int> epochs_flag(subparser, "epochs", "epochs", {"epochs"}, static_cast<int>(defaults.epoch_count));
  args::ValueFlag<int> clients_flag(
      subparser, "clients", "clients", {"clients"}, static_cast<int>(defaults.client_count)
  );
  args::ValueFlag<int> load_balancers_flag(
      subparser, "load-balancers", "load balancers", {"load-balancers", "lbs"},
      static_cast<int>(defaults.load_balancer_count)
  );
  args::ValueFlag<int> suborams_flag(
      subparser, "suborams", "suborams", {"suborams"}, static_cast<int>(defaults.suboram_count)
  );
  args::ValueFlag<int> lb_input_flag(
      subparser, "lb-input-count", "lb input count", {"lb-input-count"}, static_cast<int>(defaults.lb_input_count)
  );
  args::ValueFlag<int> payload_flag(
      subparser, "payload-bytes", "payload bytes", {"payload-bytes"}, static_cast<int>(defaults.payload_bytes)
  );
  args::ValueFlag<int> suboram_blocks_flag(
      subparser, "suboram-blocks", "suboram blocks", {"suboram-blocks"}, static_cast<int>(defaults.suboram_block_count)
  );
  args::ValueFlag<int> lambda_flag(
      subparser, "router-lambda", "router lambda", {"router-lambda"}, static_cast<int>(defaults.router_lambda)
  );
  args::ValueFlag<std::string> backend_flag(subparser, "backend", "backend", {"backend"}, "o2th");
  args::ValueFlag<int> client_pipeline_flag(
      subparser, "client-pipeline", "client pipeline", {"client-pipeline"},
      static_cast<int>(defaults.client_pipeline_depth)
  );
  args::ValueFlag<int> lb_pipeline_flag(
      subparser, "lb-pipeline", "lb pipeline", {"lb-pipeline"}, static_cast<int>(defaults.lb_pipeline_depth)
  );
  args::ValueFlag<int> suboram_pipeline_flag(
      subparser, "suboram-pipeline", "suboram pipeline", {"suboram-pipeline"},
      static_cast<int>(defaults.suboram_pipeline_depth)
  );
  args::ValueFlag<int> lbrouter_parallelism_flag(
      subparser, "parallelism", "lbrouter parallelism", {"lbrouter-parallelism"},
      static_cast<int>(defaults.lbrouter_parallelism)
  );
  args::ValueFlag<int> o2th_parallelism_flag(
      subparser, "parallelism", "o2th parallelism", {"o2th-parallelism"}, static_cast<int>(defaults.o2th_parallelism)
  );
  args::ValueFlag<int> pm_access_parallelism_flag(
      subparser, "parallelism", "pmchain access parallelism", {"pmchain-access-parallelism"},
      static_cast<int>(defaults.pmchain_access_parallelism)
  );
  args::ValueFlag<int> pm_oram_parallelism_flag(
      subparser, "parallelism", "pmchain oram parallelism", {"pmchain-oram-parallelism"},
      static_cast<int>(defaults.pmchain_oram_parallelism)
  );
  args::ValueFlag<int> pm_eviction_parallelism_flag(
      subparser, "parallelism", "pmchain eviction parallelism", {"pmchain-eviction-parallelism"},
      static_cast<int>(defaults.pmchain_eviction_parallelism)
  );
  args::ValueFlag<int> pm_bucket_real_flag(
      subparser, "size", "pmchain bucket real", {"pmchain-bucket-real"}, static_cast<int>(defaults.pmchain_bucket_real)
  );
  args::ValueFlag<int> pm_bucket_dummy_flag(
      subparser, "size", "pmchain bucket dummy", {"pmchain-bucket-dummy"},
      static_cast<int>(defaults.pmchain_bucket_dummy)
  );
  args::ValueFlag<int> pm_split_factor_flag(
      subparser, "factor", "pmchain split factor", {"pmchain-split-factor"},
      static_cast<int>(defaults.pmchain_split_factor)
  );
  args::ValueFlag<int> pm_routing_depth_flag(
      subparser, "depth", "pmchain routing depth", {"pmchain-routing-depth"},
      static_cast<int>(defaults.pmchain_routing_depth)
  );
  args::ValueFlag<int> pm_evict_batch_flag(
      subparser, "count", "pmchain evict batch", {"pmchain-evict-batch"}, static_cast<int>(defaults.pmchain_evict_batch)
  );
  args::ValueFlag<unsigned long long> pm_disjoint_window_flag(
      subparser, "window", "pmchain disjoint window", {"pmchain-disjoint-window"}, defaults.pmchain_disjoint_window
  );
  args::ValueFlag<int> telemetry_flag(
      subparser, "telemetry-epochs", "telemetry epochs", {"telemetry-epochs"},
      static_cast<int>(defaults.telemetry_interval_epochs)
  );
  subparser.Parse();

  types::scooby_omap_intent cfg = defaults;
  cfg.auto_assign_role = true;

  auto require_positive = [](const char* label, int value) {
    if (value <= 0) {
      throw args::Error(std::string(label) + " must be > 0");
    }
  };
  auto require_nonnegative = [](const char* label, int value) {
    if (value < 0) {
      throw args::Error(std::string(label) + " must be >= 0");
    }
  };
  auto maybe_assign_uint = [&](args::ValueFlag<int>& flag, std::uint32_t& target, const char* label, bool positive) {
    if (!flag.Matched()) {
      return;
    }
    const int value = args::get(flag);
    if (positive) {
      require_positive(label, value);
    } else {
      require_nonnegative(label, value);
    }
    target = static_cast<std::uint32_t>(value);
  };

  maybe_assign_uint(epochs_flag, cfg.epoch_count, "epochs", true);
  maybe_assign_uint(clients_flag, cfg.client_count, "clients", true);
  maybe_assign_uint(load_balancers_flag, cfg.load_balancer_count, "load-balancers", true);
  maybe_assign_uint(suborams_flag, cfg.suboram_count, "suborams", true);
  maybe_assign_uint(lb_input_flag, cfg.lb_input_count, "lb-input-count", true);
  maybe_assign_uint(payload_flag, cfg.payload_bytes, "payload-bytes", true);
  maybe_assign_uint(suboram_blocks_flag, cfg.suboram_block_count, "suboram-blocks", true);
  maybe_assign_uint(lambda_flag, cfg.router_lambda, "router-lambda", true);
  maybe_assign_uint(client_pipeline_flag, cfg.client_pipeline_depth, "client-pipeline", true);
  maybe_assign_uint(lb_pipeline_flag, cfg.lb_pipeline_depth, "lb-pipeline", true);
  maybe_assign_uint(suboram_pipeline_flag, cfg.suboram_pipeline_depth, "suboram-pipeline", true);
  maybe_assign_uint(lbrouter_parallelism_flag, cfg.lbrouter_parallelism, "lbrouter-parallelism", true);
  maybe_assign_uint(o2th_parallelism_flag, cfg.o2th_parallelism, "o2th-parallelism", true);
  maybe_assign_uint(pm_access_parallelism_flag, cfg.pmchain_access_parallelism, "pmchain-access-parallelism", true);
  maybe_assign_uint(pm_bucket_real_flag, cfg.pmchain_bucket_real, "pmchain-bucket-real", true);
  maybe_assign_uint(pm_bucket_dummy_flag, cfg.pmchain_bucket_dummy, "pmchain-bucket-dummy", true);
  maybe_assign_uint(pm_split_factor_flag, cfg.pmchain_split_factor, "pmchain-split-factor", true);
  maybe_assign_uint(pm_routing_depth_flag, cfg.pmchain_routing_depth, "pmchain-routing-depth", false);
  maybe_assign_uint(pm_evict_batch_flag, cfg.pmchain_evict_batch, "pmchain-evict-batch", true);
  maybe_assign_uint(telemetry_flag, cfg.telemetry_interval_epochs, "telemetry-epochs", false);

  if (pm_oram_parallelism_flag.Matched()) {
    const int value = args::get(pm_oram_parallelism_flag);
    require_nonnegative("pmchain-oram-parallelism", value);
    cfg.pmchain_oram_parallelism = static_cast<std::uint32_t>(value);
  }
  if (pm_eviction_parallelism_flag.Matched()) {
    const int value = args::get(pm_eviction_parallelism_flag);
    require_nonnegative("pmchain-eviction-parallelism", value);
    cfg.pmchain_eviction_parallelism = static_cast<std::uint32_t>(value);
  }
  if (pm_disjoint_window_flag.Matched()) {
    cfg.pmchain_disjoint_window = args::get(pm_disjoint_window_flag);
  }
  if (backend_flag.Matched()) {
    cfg.backend = parse_backend(args::get(backend_flag));
  }

  intent.tag = types::command_tag::scooby_omap;
  intent.scooby_omap = cfg;
}

}

parse_result parse_command_line(int argc, const char** argv) {
  parse_result result{};

  args::ArgumentParser parser("scooby-node", "scooby node");
  parser.helpParams.showTerminator = false;
  parser.SetArgumentSeparations(false, false, true, true);

  args::Group global(parser, "global options");
  args::HelpFlag help_flag(global, "help", "help", {'h', "help"});
  args::CounterFlag verbose_flag(global, "verbose", "verbose", {'v', "verbose"});
  sn::util::cli::thread_option_flags thread_flags(
      global, sn::threads::thread_policy{.affinity = sn::threads::thread_affinity::inherit}
  );
  args::ValueFlag<std::size_t> recv_slots_flag(
      global, "recv-slots", "recv slots", {"recv-slots"}, k_default_recv_slots
  );
  args::ValueFlag<std::size_t> recv_slot_bytes_flag(
      global, "recv-slot-bytes", "recv slot bytes", {"recv-slot-bytes"}, k_default_recv_slot_bytes
  );
  args::Group commands(parser, "commands");
  args::Command scooby_omap(commands, "scooby-omap", "scooby omap", [&](args::Subparser& subparser) {
    configure_scooby_omap(subparser, result.intent);
  });

  try {
    parser.ParseCLI(argc, argv);
    if (result.intent.tag == types::command_tag::none) {
      throw args::Error("no command specified");
    }
    result.verbosity = static_cast<std::uint32_t>(verbose_flag.Get());
    result.thread_policy = thread_flags.resolve();
    result.recv_slots = args::get(recv_slots_flag);
    result.recv_slot_bytes = args::get(recv_slot_bytes_flag);
    if (result.recv_slots == 0) {
      throw args::Error("recv-slots must be > 0");
    }
    if (result.recv_slot_bytes == 0) {
      throw args::Error("recv-slot-bytes must be > 0");
    }
  } catch (const args::Help&) {
    std::cout << parser;
    result.show_help = true;
    result.success = true;
    return result;
  } catch (const args::Error& ex) {
    std::cerr << ex.what() << '\n';
    std::cerr << parser;
    result.success = false;
    return result;
  }

  result.success = true;
  return result;
}

void apply_logging_preferences(const parse_result& result) {
  auto& root_logger = sn::util::log::global_logger();
  const int base = static_cast<int>(sn::util::log::level::info);
  const int max_level = static_cast<int>(sn::util::log::level::annoying);
  int requested = base + static_cast<int>(result.verbosity);
  if (requested > max_level) {
    requested = max_level;
  }
  root_logger.set_verbosity(static_cast<sn::util::log::level>(requested));
}

}
