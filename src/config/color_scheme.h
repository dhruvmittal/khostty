#pragma once

#include <QColor>
#include <QHash>
#include <QString>
#include <QStringList>
#include <array>

namespace khostty {

class KhosttyConfig;

struct ColorScheme {
  QString name;
  QColor bg;
  QColor fg;
  QColor cursor;
  QColor selectionBg;
  QColor selectionFg;
  std::array<QColor, 16> ansi{};

  bool isDark() const { return bg.lightnessF() < 0.5; }
  QColor color256(int index) const;

  static QStringList availableSchemeNames();
  static ColorScheme fromName(const QString &name,
                              const QHash<QString, QColor> &overrides = {});
  static ColorScheme fromPlasma();
  static ColorScheme breezeDark();
  static ColorScheme catppuccinMocha();
  static ColorScheme ghosttyDefault();
  static ColorScheme nord();
  static ColorScheme dracula();
  static ColorScheme solarizedDark();
  static ColorScheme solarizedLight();
  static ColorScheme gruvboxDark();
  static ColorScheme tokyoNight();
  static void applyOverrides(ColorScheme &scheme,
                             const QHash<QString, QColor> &overrides);
  static ColorScheme resolve(const KhosttyConfig &config);
};

} // namespace khostty
