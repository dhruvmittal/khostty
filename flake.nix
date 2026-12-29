{
  description = "Khostty: A native KDE Plasma 6 terminal emulator powered by libghostty-vt";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs = {
    self,
    nixpkgs,
    ...
  }: let
    systems = ["x86_64-linux" "aarch64-linux"];
    forAllSystems = f:
      nixpkgs.lib.genAttrs systems (system:
        f system (import nixpkgs {
          inherit system;
        }));
    mkBundledFonts = pkgs:
      pkgs.runCommand "khostty-bundled-fonts" {} ''
        mkdir -p "$out"
        for f in Regular Bold Italic BoldItalic; do
          src="$(find "${pkgs.jetbrains-mono}/share/fonts" -name "JetBrainsMono-''${f}.ttf" | head -n 1)"
          if [ -n "$src" ]; then
            ln -s "$src" "$out/"
          fi
        done
        sym="$(find "${pkgs.nerd-fonts.symbols-only}/share/fonts" -name "SymbolsNerdFontMono-Regular.ttf" | head -n 1)"
        if [ -n "$sym" ]; then
          ln -s "$sym" "$out/"
        fi
      '';
  in {
    packages = forAllSystems (system: pkgs: let
      khostty = pkgs.callPackage ./nix/khostty.nix {};
    in {
      inherit khostty;
      default = khostty;
    });

    checks = forAllSystems (system: pkgs: let
      khostty = self.packages.${system}.khostty;
      bundledFonts = mkBundledFonts pkgs;
    in {
      khostty-tests = khostty.overrideAttrs (old: {
        pname = "khostty-tests";
        cmakeFlags = ["-DBUILD_TESTING=ON"];
        doCheck = true;
        checkPhase = ''
          runHook preCheck
          export HOME="$TMPDIR"
          export XDG_RUNTIME_DIR="$TMPDIR"
          export QT_QPA_PLATFORM=offscreen
          export QT_QUICK_CONTROLS_STYLE=Basic
          export KHOSTTY_BUNDLED_FONTS_DIR="${bundledFonts}"
          ctest --output-on-failure
          runHook postCheck
        '';
      });
    });

    devShells = forAllSystems (system: pkgs: let
      bundledFonts = mkBundledFonts pkgs;
    in {
      default = pkgs.mkShell {
        inputsFrom = [self.packages.${system}.khostty];
        packages = [
          pkgs.mold
          pkgs.ccache
        ];
        shellHook = ''
          export KHOSTTY_BUNDLED_FONTS_DIR="${bundledFonts}"
          export CMAKE_CXX_COMPILER_LAUNCHER="''${CMAKE_CXX_COMPILER_LAUNCHER:-ccache}"
        '';
      };
    });
  };
}
