{
  description = "proto-automations dev tooling: coverage, profiling, leak detection";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-24.05";

  outputs = { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" "x86_64-darwin" "aarch64-darwin" ];
      forEachSystem = f: nixpkgs.lib.genAttrs systems f;

      # Analysis tooling only. The C/C++ compiler comes from the HOST:
      # the host toolchain already builds the suite cleanly, and keeping the
      # compiler off the Nix side avoids a glibc/libstdc++ ABI mismatch (Nix glibc
      # loaded under the system loader SIGFPEs at startup). It also keeps `gcov`
      # consistent with the compiler that produced the .gcda files, which
      # lcov/gcovr require.
      toolchainFor = pkgs:
        [ pkgs.cmake
          pkgs.ninja
          pkgs.lcov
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
              echo "proto-automations devShell (host compiler + Nix tools)"
              ${pkgs.lib.optionalString isLinux ''
              echo "  gcc=$(gcc -dumpversion)  gcov=$(gcov -dumpversion)  cmake=$(cmake --version | head -1 | cut -d' ' -f3)"
              echo "  tools: lcov gcovr valgrind perf flamegraph"
              ''}
              ${pkgs.lib.optionalString (!isLinux) ''
              echo "  cmake=$(cmake --version | head -1 | cut -d' ' -f3)"
              echo "  tools: lcov gcovr"
              ''}
            '';
          };
        } // pkgs.lib.optionalAttrs isLinux {
          # Valgrind deep pass: a CONSISTENT Nix toolchain (Nix gcc + Nix glibc +
          # Nix libstdc++). The target must link Nix glibc so Valgrind can use Nix's
          # glibc.debug symbols — mixing Nix glibc under the host loader SIGFPEs, and
          # the host glibc is stripped (no libc6-dbg). leakcheck.sh --valgrind builds
          # and runs inside this shell.
          valgrind = pkgs.mkShell {
            packages = [ pkgs.cmake pkgs.ninja pkgs.valgrind pkgs.glibc.debug ];
          };
        }
      );
    };
}
