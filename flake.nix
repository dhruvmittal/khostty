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
          config.allowUnfree = true;
        }));
  in {
    packages = forAllSystems (system: pkgs: let
      khostty = pkgs.callPackage ./nix/khostty.nix {};
    in {
      inherit khostty;
      default = khostty;
    });

    checks = forAllSystems (system: pkgs: let
      khostty = self.packages.${system}.khostty;
      bundledFonts = pkgs.runCommand "khostty-bundled-fonts" {} ''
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
      khostty-tests = khostty.overrideAttrs (old: {
        pname = "khostty-tests";
        cmakeFlags = (old.cmakeFlags or []) ++ ["-DBUILD_TESTING=ON"];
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
      bundledFonts = pkgs.runCommand "khostty-bundled-fonts" {} ''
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
      default = pkgs.mkShell {
        shellHook = ''
          export KHOSTTY_BUNDLED_FONTS_DIR="${bundledFonts}"
        '';
        nativeBuildInputs = [
          pkgs.cmake
          pkgs.ninja
          pkgs.pkg-config
          pkgs.kdePackages.extra-cmake-modules
          pkgs.kdePackages.wrapQtAppsHook
        ];
        buildInputs = [
          pkgs.kdePackages.qtbase
          pkgs.kdePackages.qtwayland
          pkgs.kdePackages.qtdeclarative
          pkgs.kdePackages.qtshadertools
          pkgs.kdePackages.qqc2-desktop-style
          pkgs.kdePackages.breeze
          pkgs.kdePackages.breeze-icons
          pkgs.kdePackages.plasma-integration
          pkgs.kdePackages.kconfig
          pkgs.kdePackages.kcolorscheme
          pkgs.kdePackages.kcoreaddons
          pkgs.kdePackages.ki18n
          pkgs.kdePackages.kwindowsystem
          pkgs.kdePackages.knotifications
          pkgs.fontconfig
          pkgs.freetype
          pkgs.harfbuzz
          pkgs.libghostty-vt
        ];
      };
    });
  };
}
