#include <catch2/catch_test_macros.hpp>

#include "pa_compiler.h"

#include "proto_automations/compiler/compile.hpp"
#include "proto_automations/compiler/descriptor_bundle.hpp"
#include "proto_automations/compiler/yaml_io.hpp"

#include "../fixtures/button_descset.h"
#include "pa_compiler_abi_fixtures.hpp"

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace proto_automations::compiler;

#ifndef PA_TEST_FIXTURES_DIR
#define PA_TEST_FIXTURES_DIR "fixtures"
#endif

static std::string read_fixture_file(const char* name) {
    std::ifstream in(std::string(PA_TEST_FIXTURES_DIR) + "/" + name);
    REQUIRE(in.is_open());
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static std::vector<uint8_t> pa_compile_or_fail(const uint8_t* descset, size_t descset_len,
                                                 const std::string& yaml) {
    uint8_t* out     = nullptr;
    size_t   out_len = 0;
    const char* err  = pa_compile(descset, descset_len, yaml.data(), yaml.size(), &out, &out_len);
    REQUIRE(err == nullptr);
    std::vector<uint8_t> bytes(out, out + out_len);
    pa_free_output(out);
    return bytes;
}

TEST_CASE("acceptance_abi_a1_button_compile_matches_cpp_api", "[acceptance][abi]") {
    const std::string yaml = read_fixture_file("button.yaml");

    auto bundle   = DescriptorBundle::from_bytes(button_descset, button_descset_len);
    auto cpp      = compile(parse_yaml(yaml), bundle);
    REQUIRE(cpp.error.empty());

    auto abi_bytes = pa_compile_or_fail(button_descset, button_descset_len, yaml);
    REQUIRE(abi_bytes == cpp.bytes);
}

TEST_CASE("acceptance_abi_a1_reference_bytes", "[acceptance][abi]") {
    const std::string yaml = read_fixture_file("button.yaml");
    auto abi_bytes         = pa_compile_or_fail(button_descset, button_descset_len, yaml);

    REQUIRE(abi_bytes.size() == kDemoSpecReferenceBytesLen);
    REQUIRE(std::memcmp(abi_bytes.data(), kDemoSpecReferenceBytes, kDemoSpecReferenceBytesLen) == 0);
}

TEST_CASE("acceptance_abi_roundtrip_yaml", "[acceptance][abi]") {
    const std::string yaml = read_fixture_file("button.yaml");
    auto first             = pa_compile_or_fail(button_descset, button_descset_len, yaml);

    char*  yaml_out = nullptr;
    size_t yaml_len = 0;
    const char* err =
        pa_decompile(button_descset, button_descset_len, first.data(), first.size(),
                     &yaml_out, &yaml_len);
    REQUIRE(err == nullptr);
    std::string yaml2(yaml_out, yaml_len);
    pa_free_output(yaml_out);

    auto second = pa_compile_or_fail(button_descset, button_descset_len, yaml2);
    REQUIRE(second == first);
}
