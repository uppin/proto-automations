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
    in {
      # mkShellNoCC: do NOT inject a Nix stdenv compiler — the host gcc is used.
      devShells.${system} = {
        probe = pkgs.mkShell {
          packages = [ pkgs.cmake pkgs.ninja pkgs.valgrind pkgs.glibc.debug ];
        };
        default = pkgs.mkShellNoCC {
          packages = toolchain;
          shellHook = ''
            echo "proto-automations devShell (host compiler + Nix tools)"
            echo "  gcc=$(gcc -dumpversion)  gcov=$(gcov -dumpversion)  cmake=$(cmake --version | head -1 | cut -d' ' -f3)"
            echo "  tools: lcov gcovr valgrind perf flamegraph"
          '';
        };
      };
    };
}
