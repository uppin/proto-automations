#include "proto_automations/trigger_dispatcher.hpp"
#include "proto_automations/metrics.hpp"

#include <limits>

namespace proto_automations {

namespace {
constexpr std::uint64_t kNeverFired = std::numeric_limits<std::uint64_t>::max();

void inc(Metrics* m1, Metrics* m2, std::uint64_t Metrics::*field) {
    if (m1) ++(m1->*field);
    if (m2) ++(m2->*field);
}
}

void TriggerDispatcher::reset(std::size_t trigger_count) {
    prev_condition_.assign(trigger_count, false);
    last_fire_ms_.assign(trigger_count, kNeverFired);
}

void TriggerDispatcher::dispatch(const LoadedSpec& spec, ExprEvaluator& eval, StateTree& state,
                                   std::uint64_t now_ms, IHandlerRegistry* handlers, IEmitSink* emit,
                                   Encoder& encoder, std::string& err,
                                   Metrics* global_metrics, Metrics* auto_metrics) {
    err.clear();
    const pb_size_t nt = spec.spec.triggers_count;
    if (prev_condition_.size() != static_cast<std::size_t>(nt))
        reset(nt);

    for (pb_size_t ti = 0; ti < nt; ++ti) {
        const proto_automations_Trigger& tr = spec.spec.triggers[ti];
        bool cur = eval.eval_bool(spec, tr.condition_root, state, now_ms, err);
        inc(global_metrics, auto_metrics, &Metrics::trigger_evaluations);
        if (!err.empty())
            return;

        bool fire = false;
        if (tr.fire_mode == proto_automations_FireMode_FIRE_MODE_EDGE) {
            fire = cur && !prev_condition_[ti];
        } else {
            fire = cur;
        }
        prev_condition_[ti] = cur;

        if (!fire)
            continue;

        if (tr.min_interval_ms > 0 && last_fire_ms_[ti] != kNeverFired &&
            now_ms - last_fire_ms_[ti] < tr.min_interval_ms) {
            continue;
        }
        last_fire_ms_[ti] = now_ms;
        inc(global_metrics, auto_metrics, &Metrics::triggers_fired);

        for (pb_size_t ai = 0; ai < tr.actions_count; ++ai) {
            const proto_automations_Action& ac = tr.actions[ai];
            inc(global_metrics, auto_metrics, &Metrics::actions_executed);
            if (ac.which_kind == proto_automations_Action_call_handler_tag) {
                inc(global_metrics, auto_metrics, &Metrics::call_handler_count);
                const auto& ch = ac.kind.call_handler;
                std::vector<Value> args;
                args.reserve(ch.args_count);
                for (pb_size_t k = 0; k < ch.args_count; ++k)
                    args.push_back(value_from_scalar_pb(ch.args[k]));
                if (handlers && ch.name)
                    handlers->call(ch.name, args.data(), args.size());
            } else if (ac.which_kind == proto_automations_Action_emit_message_tag) {
                inc(global_metrics, auto_metrics, &Metrics::emit_message_count);
                const auto& em = ac.kind.emit_message;
                std::vector<std::pair<std::vector<std::uint32_t>, Value>> assigns;
                for (pb_size_t k = 0; k < em.assigns_count; ++k) {
                    const proto_automations_FieldAssign& fa = em.assigns[k];
                    std::vector<std::uint32_t> path(fa.path, fa.path + fa.path_count);
                    Value v = Value::Bool(false);
                    if (fa.has_value)
                        v = value_from_scalar_pb(fa.value);
                    assigns.emplace_back(std::move(path), std::move(v));
                }
                std::vector<std::uint8_t> wire;
                std::string e2;
                if (encoder.encode_message(spec.table, em.message_id, assigns, wire, e2)) {
                    if (emit)
                        emit->emit(em.message_id, wire.data(), wire.size());
                }
            } else if (ac.which_kind == proto_automations_Action_set_state_tag) {
                inc(global_metrics, auto_metrics, &Metrics::set_state_count);
                inc(global_metrics, auto_metrics, &Metrics::state_changes);
                const auto& ss = ac.kind.set_state;
                Value nv = Value::Bool(false);
                std::string e2;
                if (!eval.eval_as_value(spec, ss.value_expr, state, now_ms, nv, e2))
                    continue;
                std::vector<std::uint32_t> path(ss.path, ss.path + ss.path_count);
                state.set_at_path(path, std::move(nv));
            }
        }
    }
}

} // namespace proto_automations
