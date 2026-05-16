#include "ProtoAutomations.h"

struct ProtoAutomations::Registry final : proto_automations::IHandlerRegistry,
                                          proto_automations::IEmitSink {
    std::map<std::string, ProtoAutomations::HandlerFn> handlers;
    ProtoAutomations::EmitFn emit_fn;

    bool call(const char* name, const proto_automations::Value* args,
              std::size_t arg_count) override {
        auto it = handlers.find(std::string(name));
        if (it == handlers.end())
            return false;
        return it->second(args, arg_count);
    }

    void emit(std::uint32_t message_id, const std::uint8_t* data, std::size_t len) override {
        if (emit_fn)
            emit_fn(message_id, data, len);
    }
};

ProtoAutomations::~ProtoAutomations() = default;

ProtoAutomations::ProtoAutomations() : registry_(std::make_unique<Registry>()) {
    engine_.set_clock(this);
    engine_.set_handlers(registry_.get());
    engine_.set_emit_sink(registry_.get());
}

proto_automations::Engine::LoadResult ProtoAutomations::load_spec(const uint8_t* data, size_t len,
                                                                  String& err_out) {
    std::string err;
    auto r = engine_.load_spec(data, len, err);
    err_out = err.c_str();
    return r;
}

void ProtoAutomations::on_message(uint32_t msg_id, const uint8_t* payload, size_t len) {
    engine_.on_message(msg_id, payload, len);
}

void ProtoAutomations::tick() {
    engine_.tick();
}

void ProtoAutomations::register_handler(const char* name, HandlerFn fn) {
    registry_->handlers[std::string(name)] = std::move(fn);
}

void ProtoAutomations::set_emit_sink(EmitFn fn) {
    registry_->emit_fn = std::move(fn);
}

std::uint64_t ProtoAutomations::now_ms() const {
    return static_cast<std::uint64_t>(millis());
}
