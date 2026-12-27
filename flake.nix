{
  description = "proto-automations dev tooling: coverage, profiling, leak detection";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-24.05";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" "x86_64-darwin" "aarch64-darwin" ];
      forEachSystem = f: nixpkgs.lib.genAttrs systems f;

      # Analysis tooling only. Bazel comes from the host, and downloads the C/C++
      # compiler and its matching gcov itself (MODULE.bazel).
      toolchainFor = pkgs:
        [ pkgs.lcov
          pkgs.gcovr
          pkgs.python3
          pkgs.protobuf
          pkgs.nanopb
        ] ++ pkgs.lib.optionals pkgs.stdenv.isLinux [
          pkgs.valgrind
          pkgs.linuxPackages.perf
          pkgs.flamegraph
        ];
    in {
      apps = forEachSystem (system:
        let
          pkgs = import nixpkgs { inherit system; };
          toolchain = toolchainFor pkgs;
          mkApp = name: script: let
            wrapper = pkgs.writeShellApplication {
              name = "pa-${name}";
              runtimeInputs = toolchain ++ [ pkgs.nix ];
              text = ''exec "$PWD/scripts/${script}" "$@"'';
            };
          in { type = "app"; program = "${wrapper}/bin/pa-${name}"; };
        in {
          coverage  = mkApp "coverage"  "coverage.sh";
          leakcheck = mkApp "leakcheck" "leakcheck.sh";
          profile   = mkApp "profile"   "profile.sh";
          bench     = mkApp "bench"     "bench.sh";
        }
      );

      devShells = forEachSystem (system:
        let
          pkgs = import nixpkgs { inherit system; };
          isLinux = pkgs.stdenv.isLinux;
          toolchain = toolchainFor pkgs;
        in {
          default = pkgs.mkShellNoCC {
            packages = toolchain;
            shellHook = ''
              echo "proto-automations devShell (Bazel toolchains + Nix tools)"
              ${pkgs.lib.optionalString isLinux ''
              echo "  tools: lcov gcovr valgrind perf flamegraph"
              ''}
              ${pkgs.lib.optionalString (!isLinux) ''
              echo "  tools: lcov gcovr"
              ''}
            '';
          };
        } // pkgs.lib.optionalAttrs isLinux {
          # Valgrind deep pass. Valgrind needs glibc's debug symbols and the host glibc
          # is stripped (no libc6-dbg), so leakcheck.sh --valgrind starts the program
          # with Nix's loader and glibc. libstdc++ is linked statically.
          valgrind = pkgs.mkShellNoCC {
            packages = [ pkgs.valgrind ];
            PA_GLIBC = pkgs.glibc;
            PA_GLIBC_DEBUG = pkgs.glibc.debug;
          };
        }
      );
    };
}
