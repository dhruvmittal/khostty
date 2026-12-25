{
  lib,
  stdenv,
  cmake,
  ninja,
  pkg-config,
  kdePackages,
  fontconfig,
  freetype,
  harfbuzz,
  jetbrains-mono,
  nerd-fonts,
  libghostty-vt,
}:
stdenv.mkDerivation (finalAttrs: {
  pname = "khostty";
  version = "0.2.0";

  src = lib.cleanSourceWith {
    src = ../.;
    filter = path: type: let
      baseName = baseNameOf (toString path);
    in
      !(baseName == ".git" || baseName == "build" || baseName == "result");
  };

  cmakeFlags = [
    "-DBUILD_TESTING=OFF"
  ];

  nativeBuildInputs = [
    cmake
    ninja
    pkg-config
    kdePackages.extra-cmake-modules
    kdePackages.wrapQtAppsHook
  ];

  buildInputs = [
    kdePackages.qtbase
    kdePackages.qtwayland
    kdePackages.qtdeclarative
    kdePackages.qtshadertools
    kdePackages.qqc2-desktop-style
    kdePackages.breeze
    kdePackages.breeze-icons
    kdePackages.plasma-integration
    kdePackages.kconfig
    kdePackages.kcolorscheme
    kdePackages.kcoreaddons
    kdePackages.ki18n
    kdePackages.kwindowsystem
    kdePackages.knotifications
    fontconfig
    freetype
    harfbuzz
    libghostty-vt
  ];

  postInstall = ''
    fontDir="$out/share/khostty/fonts"
    mkdir -p "$fontDir"
    for f in Regular Bold Italic BoldItalic; do
      src="$(find "${jetbrains-mono}/share/fonts" -name "JetBrainsMono-''${f}.ttf" | head -n 1)"
      if [ -n "$src" ]; then
        cp -L "$src" "$fontDir/"
      fi
    done
    sym="$(find "${nerd-fonts.symbols-only}/share/fonts" -name "SymbolsNerdFontMono-Regular.ttf" | head -n 1)"
    if [ -n "$sym" ]; then
      cp -L "$sym" "$fontDir/"
    fi
  '';

  meta = {
    description = "A native KDE Plasma 6 terminal emulator powered by libghostty-vt";
    license = lib.licenses.mit;
    platforms = [
      "x86_64-linux"
      "aarch64-linux"
    ];
    mainProgram = "khostty";
  };
})
