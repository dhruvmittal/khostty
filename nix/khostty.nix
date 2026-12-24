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
