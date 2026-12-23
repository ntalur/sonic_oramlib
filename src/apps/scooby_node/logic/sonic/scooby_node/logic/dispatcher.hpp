#pragma once

#include "sonic/scooby_node/types/context.hpp"
#include "sonic/scooby_node/types/intents.hpp"
#include "sonic/scooby_omap/runner.hpp"

namespace sn::scooby::logic {

inline types::command_result execute_command(const types::command_intent& intent, types::execution_context& ctx) {
  switch (intent.tag) {
  case types::command_tag::scooby_omap:
    return sn::scooby::omap::run(intent.scooby_omap, ctx);
  case types::command_tag::none:
  default:
    return types::make_result(types::result_status::invalid_arguments, "command not implemented");
  }
}

}
