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

ProtoAutomations::LoadResult ProtoAutomations::load_spec(const char* name, const uint8_t* data,
                                                         size_t len, String& err_out) {
    std::string err;
    auto r = engine_.load_spec(std::string(name), data, len, err);
    err_out = err.c_str();
    return r;
}

ProtoAutomations::LoadResult ProtoAutomations::load_spec(const uint8_t* data, size_t len,
                                                         String& err_out) {
    return load_spec("default", data, len, err_out);
}

bool ProtoAutomations::unload(const char* name) {
    return engine_.unload(std::string(name));
}

bool ProtoAutomations::pause(const char* name) {
    return engine_.pause(std::string(name));
}

bool ProtoAutomations::resume(const char* name) {
    return engine_.resume(std::string(name));
}

bool ProtoAutomations::has_automation(const char* name) const {
    return engine_.has_automation(std::string(name));
}

bool ProtoAutomations::is_paused(const char* name) const {
    return engine_.is_paused(std::string(name));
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

void ProtoAutomations::set_value(const std::vector<uint32_t>& path, proto_automations::Value val) {
    engine_.set_value(path, std::move(val));
}

void ProtoAutomations::set_values(
    std::vector<std::pair<std::vector<uint32_t>, proto_automations::Value>> assignments) {
    engine_.set_values(std::move(assignments));
}

ProtoAutomations::WatchId ProtoAutomations::watch(const std::vector<uint32_t>& path, WatchFn fn) {
    return engine_.watch(path, std::move(fn));
}

bool ProtoAutomations::unwatch(WatchId id) {
    return engine_.unwatch(id);
}

const proto_automations::Metrics& ProtoAutomations::metrics() const {
    return engine_.metrics();
}

const proto_automations::Metrics* ProtoAutomations::automation_metrics(const char* name) const {
    return engine_.automation_metrics(std::string(name));
}

void ProtoAutomations::reset_metrics() {
    engine_.reset_metrics();
}

void ProtoAutomations::reset_metrics(const char* name) {
    engine_.reset_metrics(std::string(name));
}

std::uint64_t ProtoAutomations::now_ms() const {
    return static_cast<std::uint64_t>(millis());
}
