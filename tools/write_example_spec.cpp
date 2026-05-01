/**
 * One-shot host tool: writes example/spec/example_spec.pb (minimal valid AutomationSpec).
 * Build: see README "Regenerating example spec".
 */
#include <automation_spec.pb.h>
#include <pb_encode.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>

int main() {
    proto_automations_AutomationSpec s = proto_automations_AutomationSpec_init_zero;

    s.messages_count = 1;
    s.messages[0].id = 1;
    s.messages[0].fields_count = 1;
    s.messages[0].fields[0].tag = 1;
    s.messages[0].fields[0].kind = proto_automations_ScalarKind_SCALAR_KIND_BOOL;
    std::strncpy(s.messages[0].fields[0].name, "enabled", sizeof(s.messages[0].fields[0].name));
    s.root_msg_id = 1;

    s.expr_nodes_count = 2;
    s.expr_nodes[0].kind = proto_automations_ExprKind_EXPR_KIND_FIELD_REF;
    s.expr_nodes[0].field_path_count = 1;
    s.expr_nodes[0].field_path[0] = 1;

    s.expr_nodes[1].kind = proto_automations_ExprKind_EXPR_KIND_EDGE;
    s.expr_nodes[1].edge_kind = proto_automations_EdgeKind_EDGE_KIND_RISING;
    s.expr_nodes[1].child_indices_count = 1;
    s.expr_nodes[1].child_indices[0] = 0;

    s.triggers_count = 1;
    s.triggers[0].condition_root = 1;
    s.triggers[0].fire_mode = proto_automations_FireMode_FIRE_MODE_EDGE;
    s.triggers[0].actions_count = 1;
    s.triggers[0].actions[0].which_kind = proto_automations_Action_call_handler_tag;
    std::strncpy(s.triggers[0].actions[0].kind.call_handler.name, "on_enabled_edge",
                 sizeof(s.triggers[0].actions[0].kind.call_handler.name));

    std::vector<std::uint8_t> buf(65536);
    pb_ostream_t stream = pb_ostream_from_buffer(buf.data(), buf.size());
    if (!pb_encode(&stream, proto_automations_AutomationSpec_fields, &s))
        return 2;

    std::ofstream out("example/spec/example_spec.pb", std::ios::binary);
    out.write(reinterpret_cast<const char*>(buf.data()),
              static_cast<std::streamsize>(stream.bytes_written));
    return out ? 0 : 3;
}
