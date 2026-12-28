#include "proto_automations/engine.hpp"
#include "proto_automations/ports.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

namespace pa = proto_automations;

namespace {

struct Clock final : pa::IClock {
    std::uint64_t now_ms() const override { return 0; }
};

struct Handlers final : pa::IHandlerRegistry {
    std::map<std::string, int> calls;
    bool call(const char* name, const pa::Value*, std::size_t) override {
        calls[name]++;
        return true;
    }
};

int check(bool ok, const char* what) {
    if (!ok) std::fprintf(stderr, "FAILED: %s\n", what);
    return ok ? 0 : 1;
}

} // namespace

int main() {
    std::ifstream f(std::getenv("RELAY_SPEC"), std::ios::binary);
    const std::vector<char> spec((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());

    Clock    clock;
    Handlers handlers;
    pa::Engine engine;
    engine.set_clock(&clock);
    engine.set_handlers(&handlers);

    std::string err;
    if (engine.load_spec("relay", reinterpret_cast<const std::uint8_t*>(spec.data()), spec.size(), err) !=
        pa::Engine::LoadResult::kOk) {
        std::fprintf(stderr, "load_spec: %s\n", err.c_str());
        return 1;
    }

    int failures = 0;
    engine.set_value({1}, pa::Value::Double(12.0));
    engine.tick();
    failures += check(handlers.calls["relay_on"] == 0 && handlers.calls["relay_off"] == 0, "no action between 10 V and 15 V");

    engine.set_value({1}, pa::Value::Double(15.2));
    engine.tick();
    failures += check(handlers.calls["relay_on"] == 1, "relay_on at 15.2 V");

    engine.set_value({1}, pa::Value::Double(9.5));
    engine.tick();
    failures += check(handlers.calls["relay_off"] == 1, "relay_off at 9.5 V");
    return failures;
}
