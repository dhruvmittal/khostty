#include "config/color_scheme.h"
#include "config/khostty_config.h"

#include <KColorScheme>
#include <QPalette>
#include <algorithm>
#include <array>

namespace khostty {

namespace {
constexpr std::array<int, 6> kCubeLevels = {0, 95, 135, 175, 215, 255};

std::array<QColor, 16> breezeLightAnsi() {
  return {{
      QColor(0x23, 0x26, 0x27), // 0 black
      QColor(0xed, 0x15, 0x15), // 1 red
      QColor(0x11, 0xd1, 0x16), // 2 green
      QColor(0xf6, 0x74, 0x00), // 3 yellow
      QColor(0x1d, 0x99, 0xf3), // 4 blue
      QColor(0x9b, 0x59, 0xb6), // 5 magenta
      QColor(0x1a, 0xbc, 0x9c), // 6 cyan
      QColor(0x7f, 0x8c, 0x8d), // 7 white
      QColor(0x5a, 0x62, 0x66), // 8 bright black
      QColor(0xc0, 0x39, 0x2b), // 9 bright red
      QColor(0x1c, 0xdc, 0x9a), // 10 bright green
      QColor(0xfd, 0xbc, 0x4b), // 11 bright yellow
      QColor(0x3d, 0xae, 0xe9), // 12 bright blue
      QColor(0x8e, 0x44, 0xad), // 13 bright magenta
      QColor(0x16, 0xa0, 0x85), // 14 bright cyan
      QColor(0x23, 0x26, 0x27), // 15 bright white
  }};
}
} // namespace

QColor ColorScheme::color256(int index) const {
  if (index < 0 || index > 255) {
    return fg;
  }
  if (index < 16) {
    return ansi[static_cast<size_t>(index)];
  }
  if (index < 232) {
    const int n = index - 16;
    const int r = kCubeLevels[static_cast<size_t>(n / 36)];
    const int g = kCubeLevels[static_cast<size_t>((n / 6) % 6)];
    const int b = kCubeLevels[static_cast<size_t>(n % 6)];
    return QColor(r, g, b);
  }
  const int gray = 8 + 10 * (index - 232);
  return QColor(gray, gray, gray);
}

QStringList ColorScheme::availableSchemeNames() {
  return {
      QStringLiteral("Plasma"),
      QStringLiteral("Breeze Dark"),
      QStringLiteral("Catppuccin Mocha"),
      QStringLiteral("Dracula"),
      QStringLiteral("Ghostty Default"),
      QStringLiteral("Gruvbox Dark"),
      QStringLiteral("Nord"),
      QStringLiteral("Solarized Dark"),
      QStringLiteral("Solarized Light"),
      QStringLiteral("Tokyo Night"),
  };
}

ColorScheme ColorScheme::breezeDark() {
  ColorScheme s;
  s.name = QStringLiteral("Breeze Dark");
  s.bg = QColor(QStringLiteral("#232629"));
  s.fg = QColor(QStringLiteral("#fcfcfc"));
  s.cursor = QColor(QStringLiteral("#fcfcfc"));
  s.selectionBg = QColor(QStringLiteral("#3daee9"));
  s.selectionFg = QColor(QStringLiteral("#fcfcfc"));
  s.ansi = {{
      QColor(QStringLiteral("#232627")), // 0
      QColor(QStringLiteral("#ed1515")), // 1
      QColor(QStringLiteral("#11d116")), // 2
      QColor(QStringLiteral("#f67400")), // 3
      QColor(QStringLiteral("#1d99f3")), // 4
      QColor(QStringLiteral("#9b59b6")), // 5
      QColor(QStringLiteral("#1abc9c")), // 6
      QColor(QStringLiteral("#fcfcfc")), // 7
      QColor(QStringLiteral("#7f8c8d")), // 8
      QColor(QStringLiteral("#c0392b")), // 9
      QColor(QStringLiteral("#1cdc9a")), // 10
      QColor(QStringLiteral("#fdbc4b")), // 11
      QColor(QStringLiteral("#3daee9")), // 12
      QColor(QStringLiteral("#8e44ad")), // 13
      QColor(QStringLiteral("#16a085")), // 14
      QColor(QStringLiteral("#ffffff")), // 15
  }};
  return s;
}

ColorScheme ColorScheme::catppuccinMocha() {
  ColorScheme s;
  s.name = QStringLiteral("Catppuccin Mocha");
  s.bg = QColor(QStringLiteral("#1e1e2e"));
  s.fg = QColor(QStringLiteral("#cdd6f4"));
  s.cursor = QColor(QStringLiteral("#f5e0dc"));
  s.selectionBg = QColor(QStringLiteral("#585b70"));
  s.selectionFg = QColor(QStringLiteral("#cdd6f4"));
  s.ansi = {{
      QColor(QStringLiteral("#45475a")), // 0 surface1
      QColor(QStringLiteral("#f38ba8")), // 1 red
      QColor(QStringLiteral("#a6e3a1")), // 2 green
      QColor(QStringLiteral("#f9e2af")), // 3 yellow
      QColor(QStringLiteral("#89b4fa")), // 4 blue
      QColor(QStringLiteral("#f5c2e7")), // 5 pink
      QColor(QStringLiteral("#94e2d5")), // 6 teal
      QColor(QStringLiteral("#bac2de")), // 7 subtext1
      QColor(QStringLiteral("#585b70")), // 8 surface2
      QColor(QStringLiteral("#f38ba8")), // 9 red
      QColor(QStringLiteral("#a6e3a1")), // 10 green
      QColor(QStringLiteral("#f9e2af")), // 11 yellow
      QColor(QStringLiteral("#89b4fa")), // 12 blue
      QColor(QStringLiteral("#f5c2e7")), // 13 pink
      QColor(QStringLiteral("#94e2d5")), // 14 teal
      QColor(QStringLiteral("#a6adc8")), // 15 subtext0
  }};
  return s;
}

ColorScheme ColorScheme::ghosttyDefault() {
  ColorScheme s;
  s.name = QStringLiteral("Ghostty Default");
  s.bg = QColor(QStringLiteral("#282c34"));
  s.fg = QColor(QStringLiteral("#ffffff"));
  s.cursor = QColor(QStringLiteral("#ffffff"));
  s.selectionBg = QColor(QStringLiteral("#3e4451"));
  s.selectionFg = QColor(QStringLiteral("#ffffff"));
  s.ansi = {{
      QColor(QStringLiteral("#1d1f21")), // 0
      QColor(QStringLiteral("#cc6666")), // 1
      QColor(QStringLiteral("#b5bd68")), // 2
      QColor(QStringLiteral("#f0c674")), // 3
      QColor(QStringLiteral("#81a2be")), // 4
      QColor(QStringLiteral("#b294bb")), // 5
      QColor(QStringLiteral("#8abeb7")), // 6
      QColor(QStringLiteral("#c5c8c6")), // 7
      QColor(QStringLiteral("#666666")), // 8
      QColor(QStringLiteral("#d54e53")), // 9
      QColor(QStringLiteral("#b9ca4a")), // 10
      QColor(QStringLiteral("#e7c547")), // 11
      QColor(QStringLiteral("#7aa6da")), // 12
      QColor(QStringLiteral("#c397d8")), // 13
      QColor(QStringLiteral("#70c0b1")), // 14
      QColor(QStringLiteral("#eaeaea")), // 15
  }};
  return s;
}

ColorScheme ColorScheme::nord() {
  ColorScheme s;
  s.name = QStringLiteral("Nord");
  s.bg = QColor(QStringLiteral("#2e3440"));
  s.fg = QColor(QStringLiteral("#d8dee9"));
  s.cursor = QColor(QStringLiteral("#d8dee9"));
  s.selectionBg = QColor(QStringLiteral("#434c5e"));
  s.selectionFg = QColor(QStringLiteral("#eceff4"));
  s.ansi = {{
      QColor(QStringLiteral("#3b4252")), // 0
      QColor(QStringLiteral("#bf616a")), // 1
      QColor(QStringLiteral("#a3be8c")), // 2
      QColor(QStringLiteral("#ebcb8b")), // 3
      QColor(QStringLiteral("#81a1c1")), // 4
      QColor(QStringLiteral("#b48ead")), // 5
      QColor(QStringLiteral("#88c0d0")), // 6
      QColor(QStringLiteral("#e5e9f0")), // 7
      QColor(QStringLiteral("#4c566a")), // 8
      QColor(QStringLiteral("#bf616a")), // 9
      QColor(QStringLiteral("#a3be8c")), // 10
      QColor(QStringLiteral("#ebcb8b")), // 11
      QColor(QStringLiteral("#81a1c1")), // 12
      QColor(QStringLiteral("#b48ead")), // 13
      QColor(QStringLiteral("#8fbcbb")), // 14
      QColor(QStringLiteral("#eceff4")), // 15
  }};
  return s;
}

ColorScheme ColorScheme::dracula() {
  ColorScheme s;
  s.name = QStringLiteral("Dracula");
  s.bg = QColor(QStringLiteral("#282a36"));
  s.fg = QColor(QStringLiteral("#f8f8f2"));
  s.cursor = QColor(QStringLiteral("#f8f8f2"));
  s.selectionBg = QColor(QStringLiteral("#44475a"));
  s.selectionFg = QColor(QStringLiteral("#f8f8f2"));
  s.ansi = {{
      QColor(QStringLiteral("#21222c")), // 0
      QColor(QStringLiteral("#ff5555")), // 1
      QColor(QStringLiteral("#50fa7b")), // 2
      QColor(QStringLiteral("#f1fa8c")), // 3
      QColor(QStringLiteral("#bd93f9")), // 4
      QColor(QStringLiteral("#ff79c6")), // 5
      QColor(QStringLiteral("#8be9fd")), // 6
      QColor(QStringLiteral("#f8f8f2")), // 7
      QColor(QStringLiteral("#6272a4")), // 8
      QColor(QStringLiteral("#ff6e6e")), // 9
      QColor(QStringLiteral("#69ff94")), // 10
      QColor(QStringLiteral("#ffffa5")), // 11
      QColor(QStringLiteral("#d6acff")), // 12
      QColor(QStringLiteral("#ff92df")), // 13
      QColor(QStringLiteral("#a4ffff")), // 14
      QColor(QStringLiteral("#ffffff")), // 15
  }};
  return s;
}

ColorScheme ColorScheme::solarizedDark() {
  ColorScheme s;
  s.name = QStringLiteral("Solarized Dark");
  s.bg = QColor(QStringLiteral("#002b36"));
  s.fg = QColor(QStringLiteral("#839496"));
  s.cursor = QColor(QStringLiteral("#93a1a1"));
  s.selectionBg = QColor(QStringLiteral("#073642"));
  s.selectionFg = QColor(QStringLiteral("#93a1a1"));
  s.ansi = {{
      QColor(QStringLiteral("#073642")), // 0
      QColor(QStringLiteral("#dc322f")), // 1
      QColor(QStringLiteral("#859900")), // 2
      QColor(QStringLiteral("#b58900")), // 3
      QColor(QStringLiteral("#268bd2")), // 4
      QColor(QStringLiteral("#d33682")), // 5
      QColor(QStringLiteral("#2aa198")), // 6
      QColor(QStringLiteral("#eee8d5")), // 7
      QColor(QStringLiteral("#002b36")), // 8
      QColor(QStringLiteral("#cb4b16")), // 9
      QColor(QStringLiteral("#586e75")), // 10
      QColor(QStringLiteral("#657b83")), // 11
      QColor(QStringLiteral("#839496")), // 12
      QColor(QStringLiteral("#6c71c4")), // 13
      QColor(QStringLiteral("#93a1a1")), // 14
      QColor(QStringLiteral("#fdf6e3")), // 15
  }};
  return s;
}

ColorScheme ColorScheme::solarizedLight() {
  ColorScheme s;
  s.name = QStringLiteral("Solarized Light");
  s.bg = QColor(QStringLiteral("#fdf6e3"));
  s.fg = QColor(QStringLiteral("#657b83"));
  s.cursor = QColor(QStringLiteral("#586e75"));
  s.selectionBg = QColor(QStringLiteral("#eee8d5"));
  s.selectionFg = QColor(QStringLiteral("#586e75"));
  s.ansi = {{
      QColor(QStringLiteral("#073642")), // 0
      QColor(QStringLiteral("#dc322f")), // 1
      QColor(QStringLiteral("#859900")), // 2
      QColor(QStringLiteral("#b58900")), // 3
      QColor(QStringLiteral("#268bd2")), // 4
      QColor(QStringLiteral("#d33682")), // 5
      QColor(QStringLiteral("#2aa198")), // 6
      QColor(QStringLiteral("#eee8d5")), // 7
      QColor(QStringLiteral("#002b36")), // 8
      QColor(QStringLiteral("#cb4b16")), // 9
      QColor(QStringLiteral("#586e75")), // 10
      QColor(QStringLiteral("#657b83")), // 11
      QColor(QStringLiteral("#839496")), // 12
      QColor(QStringLiteral("#6c71c4")), // 13
      QColor(QStringLiteral("#93a1a1")), // 14
      QColor(QStringLiteral("#fdf6e3")), // 15
  }};
  return s;
}

ColorScheme ColorScheme::gruvboxDark() {
  ColorScheme s;
  s.name = QStringLiteral("Gruvbox Dark");
  s.bg = QColor(QStringLiteral("#282828"));
  s.fg = QColor(QStringLiteral("#ebdbb2"));
  s.cursor = QColor(QStringLiteral("#ebdbb2"));
  s.selectionBg = QColor(QStringLiteral("#504945"));
  s.selectionFg = QColor(QStringLiteral("#ebdbb2"));
  s.ansi = {{
      QColor(QStringLiteral("#282828")), // 0
      QColor(QStringLiteral("#cc241d")), // 1
      QColor(QStringLiteral("#98971a")), // 2
      QColor(QStringLiteral("#d79921")), // 3
      QColor(QStringLiteral("#458588")), // 4
      QColor(QStringLiteral("#b16286")), // 5
      QColor(QStringLiteral("#689d6a")), // 6
      QColor(QStringLiteral("#a89984")), // 7
      QColor(QStringLiteral("#928374")), // 8
      QColor(QStringLiteral("#fb4934")), // 9
      QColor(QStringLiteral("#b8bb26")), // 10
      QColor(QStringLiteral("#fabd2f")), // 11
      QColor(QStringLiteral("#83a598")), // 12
      QColor(QStringLiteral("#d3869b")), // 13
      QColor(QStringLiteral("#8ec07c")), // 14
      QColor(QStringLiteral("#ebdbb2")), // 15
  }};
  return s;
}

ColorScheme ColorScheme::tokyoNight() {
  ColorScheme s;
  s.name = QStringLiteral("Tokyo Night");
  s.bg = QColor(QStringLiteral("#1a1b26"));
  s.fg = QColor(QStringLiteral("#c0caf5"));
  s.cursor = QColor(QStringLiteral("#c0caf5"));
  s.selectionBg = QColor(QStringLiteral("#33467c"));
  s.selectionFg = QColor(QStringLiteral("#c0caf5"));
  s.ansi = {{
      QColor(QStringLiteral("#15161e")), // 0
      QColor(QStringLiteral("#f7768e")), // 1
      QColor(QStringLiteral("#9ece6a")), // 2
      QColor(QStringLiteral("#e0af68")), // 3
      QColor(QStringLiteral("#7aa2f7")), // 4
      QColor(QStringLiteral("#bb9af7")), // 5
      QColor(QStringLiteral("#7dcfff")), // 6
      QColor(QStringLiteral("#a9b1d6")), // 7
      QColor(QStringLiteral("#414868")), // 8
      QColor(QStringLiteral("#f7768e")), // 9
      QColor(QStringLiteral("#9ece6a")), // 10
      QColor(QStringLiteral("#e0af68")), // 11
      QColor(QStringLiteral("#7aa2f7")), // 12
      QColor(QStringLiteral("#bb9af7")), // 13
      QColor(QStringLiteral("#7dcfff")), // 14
      QColor(QStringLiteral("#c0caf5")), // 15
  }};
  return s;
}

ColorScheme ColorScheme::fromPlasma() {
  // Use Window role so the terminal background seamlessly matches KWin's
  // titlebar and dark Plasma themes (e.g. Nord #2e3440, Breeze Dark #232629)
  // rather than lighter View card surfaces (e.g. #3b4252).
  const KColorScheme windowScheme(QPalette::Active, KColorScheme::Window);
  const KColorScheme selScheme(QPalette::Active, KColorScheme::Selection);

  ColorScheme s;
  s.name = QStringLiteral("Plasma");
  s.bg = windowScheme.background(KColorScheme::NormalBackground).color();
  s.fg = windowScheme.foreground(KColorScheme::NormalText).color();
  s.cursor = s.fg;
  s.selectionBg = selScheme.background(KColorScheme::NormalBackground).color();
  s.selectionFg = selScheme.foreground(KColorScheme::NormalText).color();

  if (!s.bg.isValid()) {
    return breezeDark();
  }
  s.ansi = s.isDark() ? breezeDark().ansi : breezeLightAnsi();
  return s;
}

void ColorScheme::applyOverrides(ColorScheme &scheme,
                                 const QHash<QString, QColor> &overrides) {
  for (auto it = overrides.constBegin(); it != overrides.constEnd(); ++it) {
    if (!it.value().isValid()) {
      continue;
    }
    const QString key = it.key().trimmed().toLower();
    if (key == QLatin1String("bg") || key == QLatin1String("background")) {
      scheme.bg = it.value();
    } else if (key == QLatin1String("fg") ||
               key == QLatin1String("foreground")) {
      scheme.fg = it.value();
    } else if (key == QLatin1String("cursor") ||
               key == QLatin1String("cursorcolor")) {
      scheme.cursor = it.value();
    } else if (key == QLatin1String("selectionbg") ||
               key == QLatin1String("selectionbackground") ||
               key == QLatin1String("selection-background")) {
      scheme.selectionBg = it.value();
    } else if (key == QLatin1String("selectionfg") ||
               key == QLatin1String("selectionforeground") ||
               key == QLatin1String("selection-foreground")) {
      scheme.selectionFg = it.value();
    } else {
      QString numStr;
      if (key.startsWith(QLatin1String("color"))) {
        numStr = key.mid(5);
      } else if (key.startsWith(QLatin1String("ansi"))) {
        numStr = key.mid(4);
      }
      if (!numStr.isEmpty()) {
        bool ok = false;
        const int idx = numStr.toInt(&ok);
        if (ok && idx >= 0 && idx < 16) {
          scheme.ansi[static_cast<size_t>(idx)] = it.value();
        }
      }
    }
  }
}

ColorScheme ColorScheme::fromName(const QString &name,
                                  const QHash<QString, QColor> &overrides) {
  const QString lower = name.trimmed().toLower();
  ColorScheme s;
  if (lower == QLatin1String("breeze dark") ||
      lower == QLatin1String("breezedark")) {
    s = breezeDark();
  } else if (lower == QLatin1String("catppuccin mocha") ||
             lower == QLatin1String("catppuccinmocha")) {
    s = catppuccinMocha();
  } else if (lower == QLatin1String("ghostty default") ||
             lower == QLatin1String("ghosttydefault")) {
    s = ghosttyDefault();
  } else if (lower == QLatin1String("nord")) {
    s = nord();
  } else if (lower == QLatin1String("dracula")) {
    s = dracula();
  } else if (lower == QLatin1String("solarized dark") ||
             lower == QLatin1String("solarizeddark")) {
    s = solarizedDark();
  } else if (lower == QLatin1String("solarized light") ||
             lower == QLatin1String("solarizedlight")) {
    s = solarizedLight();
  } else if (lower == QLatin1String("gruvbox dark") ||
             lower == QLatin1String("gruvboxdark")) {
    s = gruvboxDark();
  } else if (lower == QLatin1String("tokyo night") ||
             lower == QLatin1String("tokyonight")) {
    s = tokyoNight();
  } else {
    s = fromPlasma();
  }
  if (!overrides.isEmpty()) {
    applyOverrides(s, overrides);
  }
  return s;
}

ColorScheme ColorScheme::resolve(const KhosttyConfig &config) {
  return fromName(config.colorSchemeName(), config.colorOverrides());
}

} // namespace khostty
