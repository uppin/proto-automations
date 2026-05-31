#include <catch2/catch_test_macros.hpp>

#include "pa_compiler.h"

#include "../fixtures/button_descset.h"

#include <cstring>
#include <string>
#include <vector>

#ifndef PA_TEST_FIXTURES_DIR
#define PA_TEST_FIXTURES_DIR "fixtures"
#endif

static const char* kValidButtonYaml = R"(messages:
  - id: ButtonMsg
    name: button_msg
    fields:
      - { tag: pressed, name: pressed }
root: ButtonMsg
triggers:
  - when: { rising: pressed }
    fire: edge
    do:
      - call: on_button_press
)";

TEST_CASE("abi_compile_null_yaml_returns_error", "[abi]") {
    uint8_t* out     = nullptr;
    size_t   out_len = 0;
    const char* err  = pa_compile(button_descset, button_descset_len, nullptr, 0, &out, &out_len);
    REQUIRE(err != nullptr);
    REQUIRE(out == nullptr);
    REQUIRE(out_len == 0);
    pa_free_output(const_cast<char*>(err));
}

TEST_CASE("abi_compile_invalid_yaml_frees_error", "[abi]") {
    const char* bad  = "not: [valid yaml";
    uint8_t*    out  = nullptr;
    size_t      out_len = 0;
    const char* err  = pa_compile(button_descset, button_descset_len, bad, std::strlen(bad),
                                  &out, &out_len);
    REQUIRE(err != nullptr);
    REQUIRE(out == nullptr);
    pa_free_output(const_cast<char*>(err));
}

TEST_CASE("abi_compile_unknown_message_returns_error", "[abi]") {
    const char* yaml = R"(messages:
  - id: ButtonMsg
    fields:
      - { tag: pressed }
root: NoSuchMessage
triggers:
  - when: { rising: pressed }
    do: [{ call: noop }]
)";
    uint8_t*    out  = nullptr;
    size_t      out_len = 0;
    const char* err  = pa_compile(button_descset, button_descset_len, yaml, std::strlen(yaml),
                                  &out, &out_len);
    REQUIRE(err != nullptr);
    REQUIRE(out == nullptr);
    pa_free_output(const_cast<char*>(err));
}

TEST_CASE("abi_decompile_invalid_spec_returns_error", "[abi]") {
    const uint8_t garbage[] = {0xde, 0xad, 0xbe, 0xef};
    char*       out     = nullptr;
    size_t      out_len = 0;
    const char* err     = pa_decompile(button_descset, button_descset_len, garbage, sizeof(garbage),
                                       &out, &out_len);
    REQUIRE(err != nullptr);
    REQUIRE(out == nullptr);
    pa_free_output(const_cast<char*>(err));
}

TEST_CASE("abi_compile_success_frees_output", "[abi]") {
    uint8_t* out     = nullptr;
    size_t   out_len = 0;
    const char* err  = pa_compile(button_descset, button_descset_len,
                                  kValidButtonYaml, std::strlen(kValidButtonYaml),
                                  &out, &out_len);
    REQUIRE(err == nullptr);
    REQUIRE(out != nullptr);
    REQUIRE(out_len > 0);
    pa_free_output(out);
}

TEST_CASE("abi_decompile_success_frees_output", "[abi]") {
    uint8_t* spec     = nullptr;
    size_t   spec_len = 0;
    const char* cerr  = pa_compile(button_descset, button_descset_len,
                                   kValidButtonYaml, std::strlen(kValidButtonYaml),
                                   &spec, &spec_len);
    REQUIRE(cerr == nullptr);

    char*  yaml_out = nullptr;
    size_t yaml_len = 0;
    const char* derr =
        pa_decompile(button_descset, button_descset_len, spec, spec_len, &yaml_out, &yaml_len);
    pa_free_output(spec);
    REQUIRE(derr == nullptr);
    REQUIRE(yaml_out != nullptr);
    REQUIRE(yaml_len > 0);
    pa_free_output(yaml_out);
}
