// Microbenchmark harness for engine hot paths. Built with -DPA_PROFILE=ON and
// profiled under perf; also runnable standalone for rough timing.
#include "proto_automations/engine.hpp"
#include "test_helpers.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace proto_automations;
using namespace proto_automations::test;

namespace {

// Bool-edge spec: msg_id 1, field tag 1, fires a handler on rising edge.
std::vector<std::uint8_t> make_spec() {
    SpecGuard sg;
    auto& s = sg.spec;
    s.messages = pb_alloc<proto_automations_MessageDescriptor>(s.messages_count, 1);
    s.messages[0].id = 1;
    s.messages[0].fields = pb_alloc<proto_automations_FieldDescriptor>(s.messages[0].fields_count, 1);
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    s.root_msg_id = 1;

    s.expr_nodes = pb_alloc<proto_automations_ExprNode>(s.expr_nodes_count, 1);
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path = pb_alloc<uint32_t>(s.expr_nodes[0].field_path_count, 1);
    s.expr_nodes[0].field_path[0] = 1;

    s.triggers = pb_alloc<proto_automations_Trigger>(s.triggers_count, 1);
    s.triggers[0].condition_root = 0;
    s.triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
    s.triggers[0].actions = pb_alloc<proto_automations_Action>(s.triggers[0].actions_count, 1);
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    s.triggers[0].actions[0].kind.call_handler.name = strdup("on_edge");

    std::vector<std::uint8_t> blob;
    encode_spec(s, blob);
    return blob;
}

std::vector<std::uint8_t> make_payload(bool value) {
    std::vector<std::uint8_t> p;
    append_tag(p, 1, 0);
    append_varint(p, value ? 1 : 0);
    return p;
}

} // namespace

int main(int argc, char** argv) {
    const long iters = (argc > 1) ? std::strtol(argv[1], nullptr, 10) : 2'000'000L;

    FakeClock clock;
    FakeHandlers handlers;
    Engine engine;
    engine.set_clock(&clock);
    engine.set_handlers(&handlers);

    auto spec = make_spec();
    std::string err;
    if (engine.load_spec("bench", spec.data(), spec.size(), err) != Engine::LoadResult::kOk) {
        std::fprintf(stderr, "load_spec failed: %s\n", err.c_str());
        return 1;
    }

    auto hi = make_payload(true);
    auto lo = make_payload(false);

    auto start = std::chrono::steady_clock::now();
    for (long i = 0; i < iters; ++i) {
        clock.t = static_cast<std::uint64_t>(i);
        const auto& p = (i & 1) ? hi : lo; // alternate to drive edges
        engine.on_message(1, p.data(), p.size());
        if ((i & 0x3FF) == 0)
            engine.tick();
    }
    auto end = std::chrono::steady_clock::now();

    double ms = std::chrono::duration<double, std::milli>(end - start).count();
    std::printf("pa_bench: %ld iters in %.2f ms (%.0f msg/s), handler calls=%d\n",
                iters, ms, iters / (ms / 1000.0), handlers.calls["on_edge"]);
    return 0;
}
