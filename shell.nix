{pkgs ? import <nixpkgs> {}}: let
  biblerunner = pkgs.callPackage ./default.nix {};
in
  # Same toolchain as the package build (GCC 16).
  (pkgs.mkShell.override {stdenv = pkgs.gcc16Stdenv;}) {
    inputsFrom = [biblerunner];

    packages = with pkgs; [
      gdb
      cmake
      ninja
      gnumake
      pkg-config

      just
      just-lsp
    ];
  }
