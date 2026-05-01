#include <Arduino.h>

#include <vector>

#include <ProtoAutomations.h>

#include "example_spec.pb.h"

namespace {

void append_varint(std::vector<uint8_t>& o, uint64_t v) {
    while (v >= 0x80) {
        o.push_back(static_cast<uint8_t>((v & 0x7F) | 0x80));
        v >>= 7;
    }
    o.push_back(static_cast<uint8_t>(v));
}

void append_tag(std::vector<uint8_t>& o, uint32_t field_num, int wire_type) {
    append_varint(o, (static_cast<uint64_t>(field_num) << 3) | static_cast<unsigned>(wire_type & 7));
}

} // namespace

static ProtoAutomations g_automation;

void setup() {
    Serial.begin(115200);
    delay(500);

    g_automation.register_handler("on_enabled_edge", [](const proto_automations::Value* args,
                                                        size_t n) -> bool {
        (void)args;
        (void)n;
        Serial.println("[handler] on_enabled_edge");
        return true;
    });

    g_automation.set_emit_sink([](uint32_t mid, const uint8_t* data, size_t len) {
        Serial.printf("[emit] message_id=%u len=%u\n", static_cast<unsigned>(mid),
                      static_cast<unsigned>(len));
        for (size_t i = 0; i < len; ++i) {
            Serial.printf("%02x", data[i]);
        }
        Serial.println();
    });

    String err;
    auto rc = g_automation.load_spec(example_spec_pb, example_spec_pb_len, err);
    if (rc != proto_automations::Engine::LoadResult::kOk) {
        Serial.printf("load_spec failed: %d %s\n", static_cast<int>(rc), err.c_str());
        return;
    }
    Serial.println("Automation spec loaded.");
}

void loop() {
    g_automation.tick();

    static uint32_t last = 0;
    const uint32_t now = millis();
    if (now - last < 4000)
        return;
    last = now;

    static bool on = false;
    on = !on;

    std::vector<uint8_t> payload;
    append_tag(payload, 1, 0);
    append_varint(payload, on ? 1 : 0);

    Serial.printf("Sending inbound bool field1=%s\n", on ? "true" : "false");
    g_automation.on_message(1, payload.data(), payload.size());
}
