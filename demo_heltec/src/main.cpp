#include <Arduino.h>
#include <U8g2lib.h>
#include <Wire.h>

#include <vector>

#include <ProtoAutomations.h>

#include "demo_spec.pb.h"

// Heltec WiFi LoRa 32 V3 — adjust for your board revision
static constexpr uint8_t PIN_OLED_SDA = 17;
static constexpr uint8_t PIN_OLED_SCL = 18;
static constexpr uint8_t PIN_OLED_RST = 21;
static constexpr uint8_t PIN_VEXT = 36;
static constexpr uint8_t PIN_BUTTON = 0;

static constexpr unsigned long DEBOUNCE_MS = 50;

static U8G2_SSD1306_128X64_NONAME_F_HW_I2C g_display(U8G2_R0, PIN_OLED_RST, PIN_OLED_SCL,
                                                       PIN_OLED_SDA);
static ProtoAutomations* g_auto = nullptr;
static int32_t g_counter = 0;
static bool g_button_state = false;
static bool g_prev_raw = false;
static unsigned long g_last_edge_ms = 0;
static bool g_display_dirty = true;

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

void send_button_state(bool pressed) {
    std::vector<uint8_t> payload;
    append_tag(payload, 1, 0);
    append_varint(payload, pressed ? 1 : 0);
    g_auto->on_message(1, payload.data(), payload.size());
}

void refresh_display() {
    g_display.clearBuffer();

    g_display.setFont(u8g2_font_6x10_tr);
    g_display.drawStr(0, 10, "Proto Automations");
    g_display.drawHLine(0, 13, 128);

    char buf[32];
    snprintf(buf, sizeof(buf), "Button: %s", g_button_state ? "PRESSED" : "released");
    g_display.drawStr(0, 28, buf);

    g_display.setFont(u8g2_font_6x10_tr);
    g_display.drawStr(0, 42, "Counter:");

    g_display.setFont(u8g2_font_logisoso22_tn);
    snprintf(buf, sizeof(buf), "%ld", static_cast<long>(g_counter));
    int w = g_display.getStrWidth(buf);
    g_display.drawStr((128 - w) / 2, 64, buf);

    g_display.sendBuffer();
}

} // namespace

void setup() {
    Serial.begin(115200);

    pinMode(PIN_VEXT, OUTPUT);
    digitalWrite(PIN_VEXT, LOW);
    delay(50);

    g_display.begin();
    g_display.clearBuffer();
    g_display.setFont(u8g2_font_6x10_tr);
    g_display.drawStr(0, 10, "Loading spec...");
    g_display.sendBuffer();

    pinMode(PIN_BUTTON, INPUT_PULLUP);
    g_prev_raw = digitalRead(PIN_BUTTON) == LOW;
    g_button_state = g_prev_raw;

    g_auto = new ProtoAutomations();

    g_auto->register_handler("on_button_press",
                             [](const proto_automations::Value*, size_t) -> bool {
                                 g_counter++;
                                 Serial.printf("[handler] on_button_press -> counter=%ld\n",
                                               static_cast<long>(g_counter));
                                 g_display_dirty = true;
                                 return true;
                             });

    String err;
    auto rc = g_auto->load_spec(demo_spec_pb, demo_spec_pb_len, err);
    if (rc != proto_automations::Engine::LoadResult::kOk) {
        Serial.printf("load_spec failed: %d %s\n", static_cast<int>(rc), err.c_str());
        g_display.clearBuffer();
        g_display.setFont(u8g2_font_6x10_tr);
        g_display.drawStr(0, 10, "SPEC LOAD FAILED");
        g_display.drawStr(0, 24, err.c_str());
        g_display.sendBuffer();
        while (true)
            delay(1000);
    }
    Serial.println("Spec loaded OK");

    send_button_state(g_button_state);
    refresh_display();
}

void loop() {
    g_auto->tick();

    bool raw = digitalRead(PIN_BUTTON) == LOW;
    unsigned long now = millis();

    if (raw != g_prev_raw) {
        g_prev_raw = raw;
        g_last_edge_ms = now;
    }

    if (raw != g_button_state && (now - g_last_edge_ms) >= DEBOUNCE_MS) {
        g_button_state = raw;
        Serial.printf("Button %s\n", g_button_state ? "PRESSED" : "released");
        send_button_state(g_button_state);
        g_display_dirty = true;
    }

    if (g_display_dirty) {
        g_display_dirty = false;
        refresh_display();
    }
}
