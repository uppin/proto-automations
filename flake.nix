{
  description = "proto-automations dev tooling: coverage, profiling, leak detection";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-24.05";

  outputs = { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs { inherit system; };
      # Analysis tooling only. The C/C++ compiler comes from the HOST (gcc 13.3):
      # the host toolchain already builds the suite cleanly, and keeping the
      # compiler off the Nix side avoids a glibc/libstdc++ ABI mismatch (Nix glibc
      # loaded under the system loader SIGFPEs at startup). It also keeps `gcov`
      # consistent with the compiler that produced the .gcda files (both host 13.3),
      # which lcov/gcovr require.
      toolchain = [
        pkgs.cmake
        pkgs.ninja
        pkgs.lcov
        pkgs.gcovr
        pkgs.valgrind
        pkgs.linuxPackages.perf
        pkgs.flamegraph
        pkgs.python3
        pkgs.protobuf
        pkgs.nanopb
      ];
      # Wrap a script as a flake app, with the analysis tools + nix (for the
      # leakcheck --valgrind re-exec into the `valgrind` devShell) on PATH.
      # Apps run from the repo root ($PWD) so scripts resolve their own paths.
      mkApp = name: script: let
        wrapper = pkgs.writeShellApplication {
          name = "pa-${name}";
          runtimeInputs = toolchain ++ [ pkgs.nix ];
          text = ''exec "$PWD/scripts/${script}" "$@"'';
        };
      in { type = "app"; program = "${wrapper}/bin/pa-${name}"; };
    in {
      apps.${system} = {
        coverage  = mkApp "coverage"  "coverage.sh";
        leakcheck = mkApp "leakcheck" "leakcheck.sh";
        profile   = mkApp "profile"   "profile.sh";
        bench     = mkApp "bench"     "bench.sh";
      };

      # mkShellNoCC: do NOT inject a Nix stdenv compiler — the host gcc is used.
      devShells.${system} = {
        # Default: host compiler (gcc 13.3) + Nix analysis tools. Used by the
        # coverage / sanitizer / profile builds (all compile with host gcc).
        default = pkgs.mkShellNoCC {
          packages = toolchain;
          shellHook = ''
            echo "proto-automations devShell (host compiler + Nix tools)"
            echo "  gcc=$(gcc -dumpversion)  gcov=$(gcov -dumpversion)  cmake=$(cmake --version | head -1 | cut -d' ' -f3)"
            echo "  tools: lcov gcovr valgrind perf flamegraph"
          '';
        };
        # Valgrind deep pass: a CONSISTENT Nix toolchain (Nix gcc + Nix glibc +
        # Nix libstdc++). The target must link Nix glibc so Valgrind can use Nix's
        # glibc.debug symbols — mixing Nix glibc under the host loader SIGFPEs, and
        # the host glibc is stripped (no libc6-dbg). leakcheck.sh --valgrind builds
        # and runs inside this shell.
        valgrind = pkgs.mkShell {
          packages = [ pkgs.cmake pkgs.ninja pkgs.valgrind pkgs.glibc.debug ];
        };
      };
    };
}
