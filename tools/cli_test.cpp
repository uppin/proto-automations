#include <catch2/catch_test_macros.hpp>

#include "proto_automations/compiler/compile.hpp"
#include "proto_automations/compiler/descriptor_bundle.hpp"
#include "proto_automations/compiler/yaml_io.hpp"

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

using namespace proto_automations::compiler;

namespace {

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

std::string fixture(const std::string& name) {
    return std::string(std::getenv("PA_FIXTURES")) + "/" + name;
}

std::string out_path(const std::string& name) {
    return std::string(std::getenv("TEST_TMPDIR")) + "/" + name;
}

int run(const std::string& cmd) {
    return std::system(cmd.c_str());
}

std::string library_compile(const std::string& yaml, const std::string& descset) {
    const auto bundle = DescriptorBundle::from_bytes(
        reinterpret_cast<const uint8_t*>(descset.data()), descset.size());
    const auto r = compile(parse_yaml(yaml), bundle);
    return std::string(r.bytes.begin(), r.bytes.end());
}

} // namespace

TEST_CASE("compile_cli_writes_the_bytes_the_library_compile_yields", "[cli]") {
    const std::string out = out_path("sensor_relay.pb");
    const std::string cmd = std::string(std::getenv("PA_COMPILE")) + " --descriptor-set " +
                            fixture("sensor_relay.descset") + " --in " + fixture("sensor_relay.yaml") +
                            " --out " + out;

    REQUIRE(run(cmd) == 0);

    const std::string expected =
        library_compile(slurp(fixture("sensor_relay.yaml")), slurp(fixture("sensor_relay.descset")));
    REQUIRE_FALSE(expected.empty());
    REQUIRE(slurp(out) == expected);
}

TEST_CASE("compile_cli_reads_stdin_and_writes_stdout_when_in_and_out_are_omitted", "[cli]") {
    const std::string out = out_path("stdio.pb");
    const std::string cmd = std::string(std::getenv("PA_COMPILE")) + " --descriptor-set " +
                            fixture("sensor_relay.descset") + " < " + fixture("sensor_relay.yaml") +
                            " > " + out;

    REQUIRE(run(cmd) == 0);
    REQUIRE(slurp(out) ==
            library_compile(slurp(fixture("sensor_relay.yaml")), slurp(fixture("sensor_relay.descset"))));
}

TEST_CASE("compile_cli_exits_non_zero_naming_the_error_for_an_invalid_spec", "[cli]") {
    const std::string bad = out_path("bad.yaml");
    std::ofstream(bad) << "messages:\n  - id: DeviceState\n    fields:\n      - { tag: no_such_field }\nroot: DeviceState\n";
    const std::string err = out_path("bad.err");

    const int rc = run(std::string(std::getenv("PA_COMPILE")) + " --descriptor-set " +
                       fixture("sensor_relay.descset") + " --in " + bad + " --out " + out_path("bad.pb") +
                       " 2> " + err);

    REQUIRE(rc != 0);
    REQUIRE(slurp(err).find("no_such_field") != std::string::npos);
}

TEST_CASE("compile_cli_exits_non_zero_for_malformed_yaml", "[cli]") {
    const std::string bad = out_path("malformed.yaml");
    std::ofstream(bad) << "not: [valid yaml";
    const std::string err = out_path("malformed.err");

    const int rc = run(std::string(std::getenv("PA_COMPILE")) + " --descriptor-set " +
                       fixture("sensor_relay.descset") + " --in " + bad + " 2> " + err);

    REQUIRE(rc != 0);
    REQUIRE_FALSE(slurp(err).empty());
}

TEST_CASE("decompile_cli_round_trips_to_the_same_bytes", "[cli]") {
    const std::string pb   = out_path("rt.pb");
    const std::string yaml = out_path("rt.yaml");
    const std::string pb2  = out_path("rt2.pb");
    const std::string ds   = fixture("sensor_relay.descset");

    REQUIRE(run(std::string(std::getenv("PA_COMPILE")) + " --descriptor-set " + ds + " --in " +
                fixture("sensor_relay.yaml") + " --out " + pb) == 0);
    REQUIRE(run(std::string(std::getenv("PA_DECOMPILE")) + " --descriptor-set " + ds + " --in " + pb +
                " --out " + yaml) == 0);
    REQUIRE(run(std::string(std::getenv("PA_COMPILE")) + " --descriptor-set " + ds + " --in " + yaml +
                " --out " + pb2) == 0);

    REQUIRE(slurp(pb2) == slurp(pb));
}
