#pragma once

#include <KSharedConfig>
#include <QColor>
#include <QHash>
#include <QObject>
#include <QString>
#include <QVariantMap>

namespace khostty {

class KhosttyConfig : public QObject {
  Q_OBJECT

  Q_PROPERTY(bool useSystemFixedFont READ useSystemFixedFont WRITE
                 setUseSystemFixedFont NOTIFY useSystemFixedFontChanged)
  Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY
                 fontFamilyChanged)
  Q_PROPERTY(
      double fontSize READ fontSize WRITE setFontSize NOTIFY fontSizeChanged)
  Q_PROPERTY(double backgroundOpacity READ backgroundOpacity WRITE
                 setBackgroundOpacity NOTIFY backgroundOpacityChanged)
  Q_PROPERTY(bool backgroundBlur READ backgroundBlur WRITE setBackgroundBlur
                 NOTIFY backgroundBlurChanged)
  Q_PROPERTY(QString colorSchemeName READ colorSchemeName WRITE
                 setColorSchemeName NOTIFY colorSchemeNameChanged)
  Q_PROPERTY(double minContrast READ minContrast WRITE setMinContrast NOTIFY
                 minContrastChanged)
  Q_PROPERTY(bool newTabInheritsPwd READ newTabInheritsPwd WRITE
                 setNewTabInheritsPwd NOTIFY newTabInheritsPwdChanged)
  Q_PROPERTY(bool newSplitInheritsPwd READ newSplitInheritsPwd WRITE
                 setNewSplitInheritsPwd NOTIFY newSplitInheritsPwdChanged)
  Q_PROPERTY(bool showHeaderOnlyOnSplit READ showHeaderOnlyOnSplit WRITE
                 setShowHeaderOnlyOnSplit NOTIFY showHeaderOnlyOnSplitChanged)
  Q_PROPERTY(bool showWorklaneScrollbar READ showWorklaneScrollbar WRITE
                 setShowWorklaneScrollbar NOTIFY showWorklaneScrollbarChanged)
  Q_PROPERTY(bool showMenuBar READ showMenuBar WRITE setShowMenuBar NOTIFY
                 showMenuBarChanged)
  Q_PROPERTY(QString customAccentColor READ customAccentColor WRITE
                 setCustomAccentColor NOTIFY customAccentColorChanged)
  Q_PROPERTY(bool allowOsc52Read READ allowOsc52Read WRITE setAllowOsc52Read
                 NOTIFY allowOsc52ReadChanged)
  Q_PROPERTY(QVariantMap colorOverridesMap READ colorOverridesMap NOTIFY
                 colorOverridesChanged)

public:
  explicit KhosttyConfig(QObject *parent = nullptr);
  explicit KhosttyConfig(KSharedConfig::Ptr config, QObject *parent = nullptr);
  ~KhosttyConfig() override = default;

  KSharedConfig::Ptr sharedConfig() const { return m_config; }

  Q_INVOKABLE void load();
  Q_INVOKABLE void save();

  bool useSystemFixedFont() const { return m_useSystemFixedFont; }
  void setUseSystemFixedFont(bool value);

  QString fontFamily() const { return m_fontFamily; }
  void setFontFamily(const QString &value);

  double fontSize() const { return m_fontSize; }
  void setFontSize(double value);

  double backgroundOpacity() const { return m_backgroundOpacity; }
  void setBackgroundOpacity(double value);

  bool backgroundBlur() const { return m_backgroundBlur; }
  void setBackgroundBlur(bool value);

  QString colorSchemeName() const { return m_colorSchemeName; }
  void setColorSchemeName(const QString &value);

  double minContrast() const { return m_minContrast; }
  void setMinContrast(double value);

  bool newTabInheritsPwd() const { return m_newTabInheritsPwd; }
  void setNewTabInheritsPwd(bool value);

  bool newSplitInheritsPwd() const { return m_newSplitInheritsPwd; }
  void setNewSplitInheritsPwd(bool value);

  bool showHeaderOnlyOnSplit() const { return m_showHeaderOnlyOnSplit; }
  void setShowHeaderOnlyOnSplit(bool value);

  bool showWorklaneScrollbar() const { return m_showWorklaneScrollbar; }
  void setShowWorklaneScrollbar(bool value);

  bool showMenuBar() const { return m_showMenuBar; }
  void setShowMenuBar(bool value);

  QString customAccentColor() const { return m_customAccentColor; }
  void setCustomAccentColor(const QString &value);

  bool allowOsc52Read() const { return m_allowOsc52Read; }
  void setAllowOsc52Read(bool value);

  QHash<QString, QColor> colorOverrides() const { return m_colorOverrides; }
  QVariantMap colorOverridesMap() const;
  Q_INVOKABLE QColor colorOverride(const QString &key) const;
  Q_INVOKABLE void setColorOverride(const QString &key, const QColor &color);
  Q_INVOKABLE void clearColorOverride(const QString &key);
  Q_INVOKABLE void clearAllColorOverrides();

  Q_INVOKABLE QString resolvedFontFamily() const;
  Q_INVOKABLE double resolvedFontSize() const;

signals:
  void useSystemFixedFontChanged(bool value);
  void fontFamilyChanged(const QString &value);
  void fontSizeChanged(double value);
  void backgroundOpacityChanged(double value);
  void backgroundBlurChanged(bool value);
  void colorSchemeNameChanged(const QString &value);
  void minContrastChanged(double value);
  void newTabInheritsPwdChanged(bool value);
  void newSplitInheritsPwdChanged(bool value);
  void showHeaderOnlyOnSplitChanged(bool value);
  void showWorklaneScrollbarChanged(bool value);
  void showMenuBarChanged(bool value);
  void customAccentColorChanged(const QString &value);
  void allowOsc52ReadChanged(bool value);
  void colorOverridesChanged();
  void configChanged();

private:
  KSharedConfig::Ptr m_config;

  bool m_useSystemFixedFont = true;
  QString m_fontFamily;
  double m_fontSize = 0.0;
  double m_backgroundOpacity = 1.0;
  bool m_backgroundBlur = false;
  QString m_colorSchemeName = QStringLiteral("Plasma");
  double m_minContrast = 1.0;
  bool m_newTabInheritsPwd = false;
  bool m_newSplitInheritsPwd = true;
  bool m_showHeaderOnlyOnSplit = true;
  bool m_showWorklaneScrollbar = false;
  bool m_showMenuBar = true;
  QString m_customAccentColor;
  bool m_allowOsc52Read = false;
  QHash<QString, QColor> m_colorOverrides;
};

} // namespace khostty
