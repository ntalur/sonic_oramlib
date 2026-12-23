#include <iostream>
#include <memory>

#include "sonic/scooby_node/cli/parser.hpp"
#include "sonic/scooby_node/logic/dispatcher.hpp"
#include "sonic/scooby_node/types/context.hpp"
#include "sonic/scooby_node/types/requirements.hpp"
#include "sonic/sgxbridge/dist/api.hpp"
#include "sonic/sgxbridge/native/threadpool_provider.hpp"
#include "sonic/threads/tuning.hpp"
#include "sonic/util/log.hpp"

namespace {

class native_environment {
public:
  explicit native_environment(sn::threads::thread_context threads) {
    state_.threads = std::move(threads);
    provider_ = sn::sgxbridge::native::make_pthread_threadpool_provider(state_);
  }

  native_environment(const native_environment&) = delete;
  native_environment& operator=(const native_environment&) = delete;

  [[nodiscard]] sn::sgxbridge::tp::provider provider() const noexcept { return provider_; }

private:
  sn::sgxbridge::native::pthread_threadpool_state state_{};
  sn::sgxbridge::tp::provider provider_{};
};

int run_node(int argc, const char** argv) {
  auto parse = sn::scooby::cli::parse_command_line(argc, argv);
  if (parse.show_help) {
    return 0;
  }
  if (!parse.success) {
    return 1;
  }

  sn::scooby::cli::apply_logging_preferences(parse);
  sn::threads::thread_context threads(parse.thread_policy);
  threads.bind_current_thread();

  native_environment env(std::move(threads));

  bool transport_initialized = false;
  if (sn::scooby::types::requires_transport(parse.intent)) {
    sn::sgxbridge::dist::config dist_cfg{};
    dist_cfg.runtime.recv_slots = parse.recv_slots;
    dist_cfg.runtime.recv_slot_bytes = parse.recv_slot_bytes;
    sn::sgxbridge::dist::init(dist_cfg);
    transport_initialized = true;
  }

  sn::scooby::types::execution_context ctx{};
  ctx.domain = sn::scooby::types::execution_domain::native;
  ctx.threadpools = env.provider();
  ctx.logger = sn::util::log::create("scooby_node");
  ctx.verbosity = parse.verbosity;
  ctx.transport_enabled = transport_initialized;

  const auto result = sn::scooby::logic::execute_command(parse.intent, ctx);
  if (transport_initialized) {
    sn::sgxbridge::dist::finalize();
  }
  if (result.status != sn::scooby::types::result_status::ok) {
    std::cerr << "command failed: " << sn::scooby::types::describe(result.status) << '\n';
    if (!result.output.empty()) {
      std::cerr << result.output.c_str() << '\n';
    }
    return 1;
  }

  if (!result.output.empty()) {
    std::cout << result.output.c_str() << '\n';
  }
  return 0;
}

}

int main(int argc, const char** argv) { return run_node(argc, argv); }
