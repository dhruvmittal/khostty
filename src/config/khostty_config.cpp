#include "config/khostty_config.h"

#include <KConfigGroup>
#include <kconfig_version.h>
#include <QFontDatabase>
#include <algorithm>
#include <cmath>

namespace khostty {

namespace {
constexpr const char *kConfigFileName = "khosttyrc";
constexpr const char *kGroupFont = "Font";
constexpr const char *kGroupAppearance = "Appearance";
constexpr const char *kGroupGeneral = "General";
constexpr const char *kGroupColors = "Colors";

QString normalizeColorKey(const QString &key) {
  return key.trimmed().toLower();
}

bool nearlyEqual(double a, double b) { return std::abs(a - b) <= 1e-6; }
} // namespace

KhosttyConfig::KhosttyConfig(QObject *parent)
    : KhosttyConfig(KSharedConfig::openConfig(QLatin1String(kConfigFileName)),
                    parent) {}

KhosttyConfig::KhosttyConfig(KSharedConfig::Ptr config, QObject *parent)
    : QObject(parent),
      m_config(config ? std::move(config)
                      : KSharedConfig::openConfig(QLatin1String(kConfigFileName))) {
  load();
}

void KhosttyConfig::load() {
  if (!m_config) {
    return;
  }
  m_config->reparseConfiguration();

  bool changed = false;

  const KConfigGroup fontGrp(m_config, QLatin1String(kGroupFont));
  const bool newUseSysFont = fontGrp.readEntry("UseSystemFixedFont", true);
  if (newUseSysFont != m_useSystemFixedFont) {
    m_useSystemFixedFont = newUseSysFont;
    emit useSystemFixedFontChanged(m_useSystemFixedFont);
    changed = true;
  }

  const QString newFontFamily = fontGrp.readEntry("FontFamily", QString());
  if (newFontFamily != m_fontFamily) {
    m_fontFamily = newFontFamily;
    emit fontFamilyChanged(m_fontFamily);
    changed = true;
  }

  const double newFontSize =
      std::max(0.0, fontGrp.readEntry("FontSize", 0.0));
  if (!nearlyEqual(newFontSize, m_fontSize)) {
    m_fontSize = newFontSize;
    emit fontSizeChanged(m_fontSize);
    changed = true;
  }

  const KConfigGroup appGrp(m_config, QLatin1String(kGroupAppearance));
  const double newOpacity =
      std::clamp(appGrp.readEntry("BackgroundOpacity", 1.0), 0.0, 1.0);
  if (!nearlyEqual(newOpacity, m_backgroundOpacity)) {
    m_backgroundOpacity = newOpacity;
    emit backgroundOpacityChanged(m_backgroundOpacity);
    changed = true;
  }

  const bool newBlur = appGrp.readEntry("BackgroundBlur", false);
  if (newBlur != m_backgroundBlur) {
    m_backgroundBlur = newBlur;
    emit backgroundBlurChanged(m_backgroundBlur);
    changed = true;
  }

  const QString newScheme =
      appGrp.readEntry("ColorScheme", QStringLiteral("Plasma")).trimmed();
  const QString resolvedScheme =
      newScheme.isEmpty() ? QStringLiteral("Plasma") : newScheme;
  if (resolvedScheme != m_colorSchemeName) {
    m_colorSchemeName = resolvedScheme;
    emit colorSchemeNameChanged(m_colorSchemeName);
    changed = true;
  }

  const double newContrast =
      std::clamp(appGrp.readEntry("MinContrast", 1.0), 1.0, 21.0);
  if (!nearlyEqual(newContrast, m_minContrast)) {
    m_minContrast = newContrast;
    emit minContrastChanged(m_minContrast);
    changed = true;
  }

  const bool newShowHeaderOnlyOnSplit =
      appGrp.readEntry("ShowHeaderOnlyOnSplit", true);
  if (newShowHeaderOnlyOnSplit != m_showHeaderOnlyOnSplit) {
    m_showHeaderOnlyOnSplit = newShowHeaderOnlyOnSplit;
    emit showHeaderOnlyOnSplitChanged(m_showHeaderOnlyOnSplit);
    changed = true;
  }

  const bool newShowScrollbar =
      appGrp.readEntry("ShowWorklaneScrollbar", false);
  if (newShowScrollbar != m_showWorklaneScrollbar) {
    m_showWorklaneScrollbar = newShowScrollbar;
    emit showWorklaneScrollbarChanged(m_showWorklaneScrollbar);
    changed = true;
  }

  const bool newShowMenuBar = appGrp.readEntry("ShowMenuBar", true);
  if (newShowMenuBar != m_showMenuBar) {
    m_showMenuBar = newShowMenuBar;
    emit showMenuBarChanged(m_showMenuBar);
    changed = true;
  }

  const QString newAccent =
      appGrp.readEntry("CustomAccentColor", QString()).trimmed();
  if (newAccent != m_customAccentColor) {
    m_customAccentColor = newAccent;
    emit customAccentColorChanged(m_customAccentColor);
    changed = true;
  }

  const KConfigGroup genGrp(m_config, QLatin1String(kGroupGeneral));
  const bool newTabPwd = genGrp.readEntry("NewTabInheritsPwd", false);
  if (newTabPwd != m_newTabInheritsPwd) {
    m_newTabInheritsPwd = newTabPwd;
    emit newTabInheritsPwdChanged(m_newTabInheritsPwd);
    changed = true;
  }

  const bool newSplitPwd = genGrp.readEntry("NewSplitInheritsPwd", true);
  if (newSplitPwd != m_newSplitInheritsPwd) {
    m_newSplitInheritsPwd = newSplitPwd;
    emit newSplitInheritsPwdChanged(m_newSplitInheritsPwd);
    changed = true;
  }

  const bool newOsc52Read = genGrp.readEntry("AllowOsc52Read", false);
  if (newOsc52Read != m_allowOsc52Read) {
    m_allowOsc52Read = newOsc52Read;
    emit allowOsc52ReadChanged(m_allowOsc52Read);
    changed = true;
  }

  QHash<QString, QColor> newOverrides;
  const KConfigGroup colorsGrp(m_config, QLatin1String(kGroupColors));
  const QStringList keys = colorsGrp.keyList();
  for (const QString &key : keys) {
    const QString hex = colorsGrp.readEntry(key, QString()).trimmed();
    const QColor col(hex);
    if (col.isValid()) {
      newOverrides.insert(normalizeColorKey(key), col);
    }
  }
  if (newOverrides != m_colorOverrides) {
    m_colorOverrides = std::move(newOverrides);
    emit colorOverridesChanged();
    changed = true;
  }

  if (changed) {
    emit configChanged();
  }
}

void KhosttyConfig::save() {
  if (!m_config) {
    return;
  }

  KConfigGroup fontGrp(m_config, QLatin1String(kGroupFont));
  fontGrp.writeEntry("UseSystemFixedFont", m_useSystemFixedFont);
  if (m_fontFamily.isEmpty()) {
    fontGrp.deleteEntry("FontFamily");
  } else {
    fontGrp.writeEntry("FontFamily", m_fontFamily);
  }
  fontGrp.writeEntry("FontSize", m_fontSize);

  KConfigGroup appGrp(m_config, QLatin1String(kGroupAppearance));
  appGrp.writeEntry("BackgroundOpacity", m_backgroundOpacity);
  appGrp.writeEntry("BackgroundBlur", m_backgroundBlur);
  appGrp.writeEntry("ColorScheme", m_colorSchemeName);
  appGrp.writeEntry("MinContrast", m_minContrast);
  appGrp.writeEntry("ShowHeaderOnlyOnSplit", m_showHeaderOnlyOnSplit);
  appGrp.writeEntry("ShowWorklaneScrollbar", m_showWorklaneScrollbar);
  appGrp.writeEntry("ShowMenuBar", m_showMenuBar);
  if (m_customAccentColor.isEmpty()) {
    appGrp.deleteEntry("CustomAccentColor");
  } else {
    appGrp.writeEntry("CustomAccentColor", m_customAccentColor);
  }

  KConfigGroup genGrp(m_config, QLatin1String(kGroupGeneral));
  genGrp.writeEntry("NewTabInheritsPwd", m_newTabInheritsPwd);
  genGrp.writeEntry("NewSplitInheritsPwd", m_newSplitInheritsPwd);
  genGrp.writeEntry("AllowOsc52Read", m_allowOsc52Read);

  KConfigGroup colorsGrp(m_config, QLatin1String(kGroupColors));
  const QStringList existingKeys = colorsGrp.keyList();
  for (const QString &key : existingKeys) {
    if (!m_colorOverrides.contains(normalizeColorKey(key))) {
      colorsGrp.deleteEntry(key);
    }
  }
  for (auto it = m_colorOverrides.constBegin(); it != m_colorOverrides.constEnd();
       ++it) {
    if (it.value().isValid()) {
      colorsGrp.writeEntry(it.key(), it.value().name(QColor::HexRgb));
    }
  }

#if KCONFIG_VERSION >= QT_VERSION_CHECK(6, 33, 0)
  m_config->syncNow();
#else
  m_config->sync();
#endif
}

void KhosttyConfig::setUseSystemFixedFont(bool value) {
  if (m_useSystemFixedFont == value) {
    return;
  }
  m_useSystemFixedFont = value;
  emit useSystemFixedFontChanged(m_useSystemFixedFont);
  emit configChanged();
}

void KhosttyConfig::setFontFamily(const QString &value) {
  if (m_fontFamily == value) {
    return;
  }
  m_fontFamily = value;
  emit fontFamilyChanged(m_fontFamily);
  emit configChanged();
}

void KhosttyConfig::setFontSize(double value) {
  const double clamped = std::max(0.0, value);
  if (nearlyEqual(m_fontSize, clamped)) {
    return;
  }
  m_fontSize = clamped;
  emit fontSizeChanged(m_fontSize);
  emit configChanged();
}

void KhosttyConfig::setBackgroundOpacity(double value) {
  const double clamped = std::clamp(value, 0.0, 1.0);
  if (nearlyEqual(m_backgroundOpacity, clamped)) {
    return;
  }
  m_backgroundOpacity = clamped;
  emit backgroundOpacityChanged(m_backgroundOpacity);
  emit configChanged();
}

void KhosttyConfig::setBackgroundBlur(bool value) {
  if (m_backgroundBlur == value) {
    return;
  }
  m_backgroundBlur = value;
  emit backgroundBlurChanged(m_backgroundBlur);
  emit configChanged();
}

void KhosttyConfig::setColorSchemeName(const QString &value) {
  const QString trimmed = value.trimmed();
  const QString resolved =
      trimmed.isEmpty() ? QStringLiteral("Plasma") : trimmed;
  if (m_colorSchemeName == resolved) {
    return;
  }
  m_colorSchemeName = resolved;
  emit colorSchemeNameChanged(m_colorSchemeName);
  emit configChanged();
}

void KhosttyConfig::setMinContrast(double value) {
  const double clamped = std::clamp(value, 1.0, 21.0);
  if (nearlyEqual(m_minContrast, clamped)) {
    return;
  }
  m_minContrast = clamped;
  emit minContrastChanged(m_minContrast);
  emit configChanged();
}

void KhosttyConfig::setNewTabInheritsPwd(bool value) {
  if (m_newTabInheritsPwd == value) {
    return;
  }
  m_newTabInheritsPwd = value;
  emit newTabInheritsPwdChanged(m_newTabInheritsPwd);
  emit configChanged();
}

void KhosttyConfig::setNewSplitInheritsPwd(bool value) {
  if (m_newSplitInheritsPwd == value) {
    return;
  }
  m_newSplitInheritsPwd = value;
  emit newSplitInheritsPwdChanged(m_newSplitInheritsPwd);
  emit configChanged();
}

void KhosttyConfig::setShowHeaderOnlyOnSplit(bool value) {
  if (m_showHeaderOnlyOnSplit == value) {
    return;
  }
  m_showHeaderOnlyOnSplit = value;
  emit showHeaderOnlyOnSplitChanged(m_showHeaderOnlyOnSplit);
  emit configChanged();
}

void KhosttyConfig::setShowWorklaneScrollbar(bool value) {
  if (m_showWorklaneScrollbar == value) {
    return;
  }
  m_showWorklaneScrollbar = value;
  emit showWorklaneScrollbarChanged(m_showWorklaneScrollbar);
  emit configChanged();
}

void KhosttyConfig::setShowMenuBar(bool value) {
  if (m_showMenuBar == value) {
    return;
  }
  m_showMenuBar = value;
  emit showMenuBarChanged(m_showMenuBar);
  emit configChanged();
}

void KhosttyConfig::setCustomAccentColor(const QString &value) {
  const QString trimmed = value.trimmed();
  if (m_customAccentColor == trimmed) {
    return;
  }
  m_customAccentColor = trimmed;
  emit customAccentColorChanged(m_customAccentColor);
  emit configChanged();
}

void KhosttyConfig::setAllowOsc52Read(bool value) {
  if (m_allowOsc52Read == value) {
    return;
  }
  m_allowOsc52Read = value;
  emit allowOsc52ReadChanged(m_allowOsc52Read);
  emit configChanged();
}

QVariantMap KhosttyConfig::colorOverridesMap() const {
  QVariantMap map;
  for (auto it = m_colorOverrides.constBegin(); it != m_colorOverrides.constEnd();
       ++it) {
    map.insert(it.key(), it.value().name(QColor::HexRgb));
  }
  return map;
}

QColor KhosttyConfig::colorOverride(const QString &key) const {
  return m_colorOverrides.value(normalizeColorKey(key));
}

void KhosttyConfig::setColorOverride(const QString &key, const QColor &color) {
  const QString norm = normalizeColorKey(key);
  if (norm.isEmpty() || !color.isValid()) {
    return;
  }
  if (m_colorOverrides.value(norm) == color) {
    return;
  }
  m_colorOverrides.insert(norm, color);
  emit colorOverridesChanged();
  emit configChanged();
}

void KhosttyConfig::clearColorOverride(const QString &key) {
  const QString norm = normalizeColorKey(key);
  if (m_colorOverrides.remove(norm) > 0) {
    emit colorOverridesChanged();
    emit configChanged();
  }
}

void KhosttyConfig::clearAllColorOverrides() {
  if (!m_colorOverrides.isEmpty()) {
    m_colorOverrides.clear();
    emit colorOverridesChanged();
    emit configChanged();
  }
}

QString KhosttyConfig::resolvedFontFamily() const {
  if (!m_useSystemFixedFont) {
    if (!m_fontFamily.trimmed().isEmpty()) {
      return m_fontFamily.trimmed();
    }
    return QStringLiteral("JetBrains Mono");
  }
  return QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
}

double KhosttyConfig::resolvedFontSize() const {
  if (!m_useSystemFixedFont && m_fontSize > 0.0) {
    return m_fontSize;
  }
  const QFont sysFixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  double pt = sysFixed.pointSizeF();
  if (pt <= 0.0) {
    pt = static_cast<double>(sysFixed.pointSize());
  }
  return pt > 0.0 ? pt : 10.0;
}

} // namespace khostty
