cmake_minimum_required(VERSION 3.16)
project(proto_automations_tests CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ── Opt-in build modes (default OFF; use a dedicated build dir for each) ───────
option(PA_COVERAGE "Build with gcov coverage instrumentation" OFF)
option(PA_SANITIZE "Build with Address/UB/Leak sanitizers"     OFF)
option(PA_PROFILE  "Build optimized with frame pointers for perf" OFF)

add_library(pa_build_mode INTERFACE)
if(PA_COVERAGE)
  target_compile_options(pa_build_mode INTERFACE --coverage -O0 -g)
  target_link_options(pa_build_mode INTERFACE --coverage)
endif()
if(PA_SANITIZE)
  target_compile_options(pa_build_mode INTERFACE
    -fsanitize=address,undefined,leak -fno-omit-frame-pointer -g)
  target_link_options(pa_build_mode INTERFACE -fsanitize=address,undefined,leak)
endif()
if(PA_PROFILE)
  target_compile_options(pa_build_mode INTERFACE -O2 -g -fno-omit-frame-pointer)
endif()

add_library(nanopb STATIC
  ../lib/proto_automations/third_party/nanopb/pb_common.c
  ../lib/proto_automations/third_party/nanopb/pb_decode.c
  ../lib/proto_automations/third_party/nanopb/pb_encode.c
)
target_include_directories(nanopb PUBLIC ../lib/proto_automations/third_party/nanopb)
target_compile_definitions(nanopb PUBLIC PB_FIELD_32BIT PB_ENABLE_MALLOC)

add_library(proto_automations_core STATIC
  ../lib/proto_automations/generated/automation_spec.pb.c
  ../lib/proto_automations/core/src/value.cpp
  ../lib/proto_automations/core/src/state_tree.cpp
  ../lib/proto_automations/core/src/decoder.cpp
  ../lib/proto_automations/core/src/encoder.cpp
  ../lib/proto_automations/core/src/loaded_spec.cpp
  ../lib/proto_automations/core/src/evaluator.cpp
  ../lib/proto_automations/core/src/trigger_dispatcher.cpp
  ../lib/proto_automations/core/src/engine.cpp
  ../lib/proto_automations/core/src/held_value.cpp
  ../lib/proto_automations/core/src/behavior_tree.cpp
)
target_include_directories(proto_automations_core PUBLIC
  ../lib/proto_automations/core/include
  ../lib/proto_automations/generated
)
target_link_libraries(proto_automations_core PUBLIC nanopb pa_build_mode)
target_compile_definitions(proto_automations_core PUBLIC PB_FIELD_32BIT PB_ENABLE_MALLOC)

include(FetchContent)
FetchContent_Declare(
  Catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG v3.5.2
)
FetchContent_MakeAvailable(Catch2)

# ── rapidyaml (amalgamated single-header/source) ──────────────────────────────
add_library(rapidyaml STATIC
  ../lib/proto_automations/third_party/rapidyaml/ryml_all.cpp
)
target_include_directories(rapidyaml PUBLIC ../lib/proto_automations/third_party/rapidyaml)
target_compile_definitions(rapidyaml PUBLIC RYML_DEFAULT_CALLBACK_USES_EXCEPTIONS)
# Suppress rapidyaml warnings — vendored code
target_compile_options(rapidyaml PRIVATE -w)

# ── Compiler library ──────────────────────────────────────────────────────────
add_library(proto_automations_compiler STATIC
  ../lib/proto_automations/compiler/src/descriptor_bundle.cpp
  ../lib/proto_automations/compiler/src/yaml_io.cpp
  ../lib/proto_automations/compiler/src/compile.cpp
  ../lib/proto_automations/compiler/src/decompile.cpp
)
target_include_directories(proto_automations_compiler PUBLIC
  ../lib/proto_automations/compiler/include
)
target_link_libraries(proto_automations_compiler PUBLIC proto_automations_core rapidyaml pa_build_mode)

# ── Slim compiler stack for WASM / C ABI (no Engine) ─────────────────────────
add_library(pa_compiler_spec STATIC
  ../lib/proto_automations/generated/automation_spec.pb.c
)
target_include_directories(pa_compiler_spec PUBLIC
  ../lib/proto_automations/generated
)
target_link_libraries(pa_compiler_spec PUBLIC nanopb)
target_compile_definitions(pa_compiler_spec PUBLIC PB_FIELD_32BIT PB_ENABLE_MALLOC)

add_library(pa_compiler_core STATIC
  ../lib/proto_automations/compiler/src/descriptor_bundle.cpp
  ../lib/proto_automations/compiler/src/yaml_io.cpp
  ../lib/proto_automations/compiler/src/compile.cpp
  ../lib/proto_automations/compiler/src/decompile.cpp
)
target_include_directories(pa_compiler_core PUBLIC
  ../lib/proto_automations/compiler/include
)
target_link_libraries(pa_compiler_core PUBLIC pa_compiler_spec rapidyaml pa_build_mode)

add_library(pa_compiler_abi STATIC
  ../wasm/src/pa_wasm.cpp
)
target_include_directories(pa_compiler_abi PUBLIC
  ../wasm/include
)
target_link_libraries(pa_compiler_abi PUBLIC pa_compiler_core)

add_executable(unit_tests
  tests/test_value.cpp
  tests/test_decoder.cpp
  tests/test_state_tree.cpp
  tests/test_expr_basic.cpp
  tests/test_expr_edge_duration_window.cpp
  tests/test_triggers.cpp
  tests/test_hot_reload.cpp
  tests/test_engine.cpp
  tests/test_external_state_api.cpp
  tests/test_state_tree_watch.cpp
  tests/test_held_value.cpp
  tests/test_metrics.cpp
  tests/test_task_queue.cpp
  tests/test_behavior_tree.cpp
  tests/test_behavior_tree_engine.cpp
  # Compiler / YAML spec tests
  tests/test_descriptor_bundle.cpp
  tests/test_yaml_compiler.cpp
  tests/test_yaml_decompiler.cpp
  tests/test_yaml_compiler_acceptance.cpp
  tests/test_yaml_roundtrip.cpp
  tests/test_field_tags_in_paths.cpp
  tests/test_pa_compiler_abi_acceptance.cpp
  tests/test_pa_compiler_abi.cpp
)
target_include_directories(unit_tests PRIVATE fixtures)
target_compile_definitions(unit_tests PRIVATE
  PA_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
target_link_libraries(unit_tests PRIVATE
  proto_automations_core proto_automations_compiler pa_compiler_abi Catch2::Catch2WithMain)

include(CTest)
add_test(NAME unit_tests COMMAND unit_tests)

# ── Benchmark harness (profiled under perf via scripts/profile.sh) ────────────
add_executable(pa_bench benchmarks/bench_main.cpp)
target_include_directories(pa_bench PRIVATE tests)
target_link_libraries(pa_bench PRIVATE proto_automations_core)
