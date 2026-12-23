#include <sgx_error.h>

#include "scooby_node_t.h"

#include "sonic/scooby_node/logic/dispatcher.hpp"
#include "sonic/scooby_node/types/context.hpp"
#include "sonic/scooby_node/types/intents.hpp"
#include "sonic/sgxbridge/common/execution_context.hpp"
#include "sonic/sgxbridge/common/sync.hpp"
#include "sonic/sgxbridge/common/threadpool.hpp"
#include "sonic/sgxbridge/dist/api.hpp"
#include "sonic/sgxbridge/enclave/runtime.hpp"
#include "sonic/sgxbridge/enclave/support.hpp"
#include "sonic/sgxbridge/enclave/threadpool_portal.hpp"
#include "sonic/sgxbridge/enclave/threadpool_provider.hpp"
#include "sonic/sgxbridge/enclave/threadpool_registry.hpp"
#include "sonic/util/log.hpp"

namespace {

struct enclave_environment {
  sn::sgxbridge::common::enclave_execution_context context{};
  sn::sgxbridge::tp::registry registry{};
  sn::sgxbridge::sync::dispatcher dispatcher{};
};

enclave_environment& global_environment() {
  static enclave_environment env;
  env.context.registry = &env.registry;
  env.context.dispatcher = &env.dispatcher;
  return env;
}

}

sgx_status_t scooby_node_run(
    const void* intent_buffer, void* result_buffer, const scooby_node_run_args* raw_args, void* host_state
) {
  if (intent_buffer == nullptr || result_buffer == nullptr) {
    return SGX_ERROR_INVALID_PARAMETER;
  }

  auto& env = global_environment();
  env.context.host_cookie = host_state;
  env.context.app_context = nullptr;
  env.context.ns_per_cycle = 0.0;
  env.context.has_cycle_scale = false;

  sn::sgxbridge::enclave::execution_context_guard guard(env.context);

  const auto* intent = static_cast<const sn::scooby::types::command_intent*>(intent_buffer);
  auto* result = static_cast<sn::scooby::types::command_result*>(result_buffer);

  sn::sgxbridge::common::run_arguments run_args{};
  if (raw_args != nullptr) {
    run_args.verbosity = raw_args->verbosity;
    run_args.flags = raw_args->flags;
  }

  sn::sgxbridge::enclave::apply_global_verbosity(run_args.verbosity);

  sn::sgxbridge::enclave::threadpool_portal portal(&env.context);
  auto provider = sn::sgxbridge::enclave::make_threadpool_provider(portal);

  sn::scooby::types::execution_context logic_ctx{};
  logic_ctx.domain = sn::scooby::types::execution_domain::sgx_enclave;
  logic_ctx.threadpools = provider;
  logic_ctx.verbosity = run_args.verbosity;
  logic_ctx.logger = sn::util::log::create("scooby_node.enclave");
  const bool transport_enabled = (run_args.flags & sn::sgxbridge::common::run_flag_enable_dist) != 0u;
  if (transport_enabled) {
    sn::sgxbridge::dist::init();
  }
  logic_ctx.transport_enabled = transport_enabled;

  sn::sgxbridge::enclave::execute_with_exception_boundary(
      logic_ctx.logger, *result,
      [](std::string_view message) {
        return sn::scooby::types::make_result(sn::scooby::types::result_status::internal_error, message);
      },
      [&]() { return sn::scooby::logic::execute_command(*intent, logic_ctx); },
      [&]() {
        if (transport_enabled) {
          sn::sgxbridge::dist::finalize();
        }
      }
  );
  return SGX_SUCCESS;
}
