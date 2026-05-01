#pragma once

#include "proto_automations/encoder.hpp"
#include "proto_automations/evaluator.hpp"
#include "proto_automations/loaded_spec.hpp"
#include "proto_automations/ports.hpp"
#include "proto_automations/state_tree.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace proto_automations {

class TriggerDispatcher {
public:
    void reset(std::size_t trigger_count);
    /** Run all triggers; may mutate state via SET_STATE actions. */
    void dispatch(const LoadedSpec& spec, ExprEvaluator& eval, StateTree& state, std::uint64_t now_ms,
                  IHandlerRegistry* handlers, IEmitSink* emit, Encoder& encoder, std::string& err);

private:
    std::vector<bool> prev_condition_;
    std::vector<std::uint64_t> last_fire_ms_;
};

} // namespace proto_automations
