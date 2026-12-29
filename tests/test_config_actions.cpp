#include <KConfig>
#include <KSharedConfig>
#include <QFile>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include "config/action_registry.h"
#include "config/color_scheme.h"
#include "config/khostty_config.h"

using khostty::ActionRegistry;
using khostty::ColorScheme;
using khostty::KhosttyConfig;

class TestConfigActions : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

  void testConfigDefaultsAndRoundTrip() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString cfgPath = tmp.filePath(QStringLiteral("khosttyrc"));

    {
      auto shared = KSharedConfig::openConfig(cfgPath, KConfig::SimpleConfig);
      KhosttyConfig cfg(shared);

      // Verify required defaults (notably showMenuBar defaults true).
      QVERIFY(cfg.useSystemFixedFont());
      QVERIFY(cfg.fontFamily().isEmpty());
      QCOMPARE(cfg.fontSize(), 0.0);
      QCOMPARE(cfg.backgroundOpacity(), 1.0);
      QVERIFY(!cfg.backgroundBlur());
      QCOMPARE(cfg.colorSchemeName(), QStringLiteral("Plasma"));
      QCOMPARE(cfg.minContrast(), 1.0);
      QVERIFY(!cfg.newTabInheritsPwd());
      QVERIFY(cfg.newSplitInheritsPwd());
      QVERIFY(cfg.showHeaderOnlyOnSplit());
      QVERIFY(!cfg.showWorklaneScrollbar());
      QVERIFY(cfg.showMenuBar());
      QVERIFY(cfg.customAccentColor().isEmpty());
      QVERIFY(!cfg.allowOsc52Read());
      QVERIFY(cfg.colorOverrides().isEmpty());

      QSignalSpy changedSpy(&cfg, &KhosttyConfig::configChanged);
      cfg.setUseSystemFixedFont(false);
      cfg.setFontFamily(QStringLiteral("JetBrains Mono"));
      cfg.setFontSize(13.5);
      cfg.setBackgroundOpacity(0.82);
      cfg.setBackgroundBlur(true);
      cfg.setColorSchemeName(QStringLiteral("Catppuccin Mocha"));
      cfg.setMinContrast(4.5);
      cfg.setNewTabInheritsPwd(true);
      cfg.setNewSplitInheritsPwd(false);
      cfg.setShowHeaderOnlyOnSplit(false);
      cfg.setShowWorklaneScrollbar(true);
      cfg.setShowMenuBar(false);
      cfg.setCustomAccentColor(QStringLiteral("#ff5500"));
      cfg.setAllowOsc52Read(true);
      cfg.setColorOverride(QStringLiteral("background"), QColor(0x10, 0x20, 0x30));
      cfg.setColorOverride(QStringLiteral("color1"), QColor(0xaa, 0xbb, 0xcc));
      QVERIFY(changedSpy.count() >= 14);

      QCOMPARE(cfg.resolvedFontFamily(), QStringLiteral("JetBrains Mono"));
      QCOMPARE(cfg.resolvedFontSize(), 13.5);

      cfg.save();
    }

    // Reload from a fresh instance pointing at the same file.
    {
      auto shared = KSharedConfig::openConfig(cfgPath, KConfig::SimpleConfig);
      KhosttyConfig reloaded(shared);
      reloaded.load();

      QVERIFY(!reloaded.useSystemFixedFont());
      QCOMPARE(reloaded.fontFamily(), QStringLiteral("JetBrains Mono"));
      QCOMPARE(reloaded.fontSize(), 13.5);
      QCOMPARE(reloaded.backgroundOpacity(), 0.82);
      QVERIFY(reloaded.backgroundBlur());
      QCOMPARE(reloaded.colorSchemeName(), QStringLiteral("Catppuccin Mocha"));
      QCOMPARE(reloaded.minContrast(), 4.5);
      QVERIFY(reloaded.newTabInheritsPwd());
      QVERIFY(!reloaded.newSplitInheritsPwd());
      QVERIFY(!reloaded.showHeaderOnlyOnSplit());
      QVERIFY(reloaded.showWorklaneScrollbar());
      QVERIFY(!reloaded.showMenuBar());
      QCOMPARE(reloaded.customAccentColor(), QStringLiteral("#ff5500"));
      QVERIFY(reloaded.allowOsc52Read());
      QCOMPARE(reloaded.colorOverride(QStringLiteral("background")),
               QColor(0x10, 0x20, 0x30));
      QCOMPARE(reloaded.colorOverride(QStringLiteral("color1")),
               QColor(0xaa, 0xbb, 0xcc));
    }
  }

  void testColorSchemesAndOverrides() {
    const QStringList names = ColorScheme::availableSchemeNames();
    QVERIFY(names.contains(QStringLiteral("Plasma")));
    QVERIFY(names.contains(QStringLiteral("Breeze Dark")));
    QVERIFY(names.contains(QStringLiteral("Catppuccin Mocha")));
    QVERIFY(names.contains(QStringLiteral("Dracula")));
    QVERIFY(names.contains(QStringLiteral("Ghostty Default")));
    QVERIFY(names.contains(QStringLiteral("Gruvbox Dark")));
    QVERIFY(names.contains(QStringLiteral("Nord")));
    QVERIFY(names.contains(QStringLiteral("Solarized Dark")));
    QVERIFY(names.contains(QStringLiteral("Solarized Light")));
    QVERIFY(names.contains(QStringLiteral("Tokyo Night")));

    QCOMPARE(ColorScheme::fromName(QStringLiteral("Nord")).bg,
             QColor(QStringLiteral("#2e3440")));
    QCOMPARE(ColorScheme::fromName(QStringLiteral("Dracula")).bg,
             QColor(QStringLiteral("#282a36")));
    QCOMPARE(ColorScheme::fromName(QStringLiteral("Solarized Dark")).bg,
             QColor(QStringLiteral("#002b36")));
    QVERIFY(ColorScheme::fromName(QStringLiteral("Solarized Dark")).isDark());
    QCOMPARE(ColorScheme::fromName(QStringLiteral("Solarized Light")).bg,
             QColor(QStringLiteral("#fdf6e3")));
    QVERIFY(!ColorScheme::fromName(QStringLiteral("Solarized Light")).isDark());
    QCOMPARE(ColorScheme::fromName(QStringLiteral("Gruvbox Dark")).bg,
             QColor(QStringLiteral("#282828")));
    QCOMPARE(ColorScheme::fromName(QStringLiteral("Tokyo Night")).bg,
             QColor(QStringLiteral("#1a1b26")));

    const ColorScheme mocha =
        ColorScheme::fromName(QStringLiteral("Catppuccin Mocha"));
    QCOMPARE(mocha.bg, QColor(QStringLiteral("#1e1e2e")));
    QCOMPARE(mocha.fg, QColor(QStringLiteral("#cdd6f4")));
    QVERIFY(mocha.isDark());

    const ColorScheme breeze =
        ColorScheme::fromName(QStringLiteral("breeze dark"));
    QCOMPARE(breeze.bg, QColor(QStringLiteral("#232629")));

    const ColorScheme ghostty =
        ColorScheme::fromName(QStringLiteral("Ghostty Default"));
    QCOMPARE(ghostty.bg, QColor(QStringLiteral("#282c34")));

    // Overrides
    QHash<QString, QColor> overrides;
    overrides.insert(QStringLiteral("bg"), QColor(0x01, 0x02, 0x03));
    overrides.insert(QStringLiteral("fg"), QColor(0xf0, 0xf1, 0xf2));
    overrides.insert(QStringLiteral("cursor"), QColor(0xff, 0x00, 0xff));
    overrides.insert(QStringLiteral("selectionBg"), QColor(0x11, 0x22, 0x33));
    overrides.insert(QStringLiteral("selectionFg"), QColor(0xee, 0xdd, 0xcc));
    overrides.insert(QStringLiteral("color15"), QColor(0x12, 0x34, 0x56));

    const ColorScheme overridden =
        ColorScheme::fromName(QStringLiteral("Breeze Dark"), overrides);
    QCOMPARE(overridden.bg, QColor(0x01, 0x02, 0x03));
    QCOMPARE(overridden.fg, QColor(0xf0, 0xf1, 0xf2));
    QCOMPARE(overridden.cursor, QColor(0xff, 0x00, 0xff));
    QCOMPARE(overridden.selectionBg, QColor(0x11, 0x22, 0x33));
    QCOMPARE(overridden.selectionFg, QColor(0xee, 0xdd, 0xcc));
    QCOMPARE(overridden.ansi[15], QColor(0x12, 0x34, 0x56));
    // Non-overridden slot preserved.
    QCOMPARE(overridden.ansi[1], breeze.ansi[1]);

    // 256-color table helper
    QCOMPARE(overridden.color256(1), breeze.ansi[1]);
    QCOMPARE(overridden.color256(16), QColor(0, 0, 0));
    QCOMPARE(overridden.color256(196), QColor(255, 0, 0));
    QCOMPARE(overridden.color256(232), QColor(8, 8, 8));
    QCOMPARE(overridden.color256(255), QColor(238, 238, 238));
  }

  void testZeroMnemonicsAndZeroAmbiguousShortcuts() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    auto shared = KSharedConfig::openConfig(
        tmp.filePath(QStringLiteral("khosttyrc")), KConfig::SimpleConfig);
    ActionRegistry reg(shared);

    // Every action from khosttyui.rc must exist.
    const QStringList requiredIds = {
        QStringLiteral("new_tab"),
        QStringLiteral("new_window"),
        QStringLiteral("close_active"),
        QStringLiteral("close_tab"),
        QStringLiteral("close_window"),
        QStringLiteral("file_quit"),
        QStringLiteral("edit_copy"),
        QStringLiteral("edit_paste"),
        QStringLiteral("edit_find"),
        QStringLiteral("open_kcommand_bar"),
        QStringLiteral("toggle_sidebar"),
        QStringLiteral("next_tab"),
        QStringLiteral("prev_tab"),
        QStringLiteral("clear_scrollback"),
        QStringLiteral("view_zoom_in"),
        QStringLiteral("view_zoom_out"),
        QStringLiteral("view_zoom_reset"),
        QStringLiteral("new_split_right"),
        QStringLiteral("new_split_down"),
        QStringLiteral("focus_prev_column"),
        QStringLiteral("focus_next_column"),
        QStringLiteral("focus_up"),
        QStringLiteral("focus_down"),
        QStringLiteral("toggle_split_zoom"),
        QStringLiteral("equalize_splits"),
        QStringLiteral("options_show_menubar"),
        QStringLiteral("options_configure_keybinding"),
        QStringLiteral("options_configure"),
        QStringLiteral("goto_tab_1"),
        QStringLiteral("goto_tab_8"),
        QStringLiteral("goto_tab_last"),
    };
    for (const QString &id : requiredIds) {
      QVERIFY2(reg.action(id) != nullptr, qPrintable(id));
    }

    // Zero '&' mnemonics in any title.
    for (int i = 0; i < reg.rowCount(); ++i) {
      const QString title =
          reg.data(reg.index(i, 0), ActionRegistry::TitleRole).toString();
      QVERIFY2(!title.contains(QLatin1Char('&')),
               qPrintable(QStringLiteral("Mnemonic '&' in title: ") + title));
    }

    // Zero ambiguous shortcuts across all actions.
    QVERIFY2(!reg.hasAmbiguousShortcuts(),
             qPrintable(reg.ambiguousShortcuts().join(QStringLiteral("; "))));

    // show_menubar defaults checked (visible).
    QVERIFY(reg.isChecked(QStringLiteral("options_show_menubar")));
  }

  void testShortcutMatchingAndMultiTabGating() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    auto shared = KSharedConfig::openConfig(
        tmp.filePath(QStringLiteral("khosttyrc")), KConfig::SimpleConfig);
    ActionRegistry reg(shared);

    QCOMPARE(reg.matchesKeyEvent(Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier),
             QStringLiteral("new_tab"));
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_O, Qt::ControlModifier | Qt::ShiftModifier),
             QStringLiteral("new_split_right"));
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_E, Qt::ControlModifier | Qt::ShiftModifier),
             QStringLiteral("new_split_down"));
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier),
             QStringLiteral("open_kcommand_bar"));
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_Enter,
                                 Qt::ControlModifier | Qt::ShiftModifier |
                                     Qt::KeypadModifier),
             QStringLiteral("toggle_split_zoom"));
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_Plus,
                                 Qt::ControlModifier | Qt::ShiftModifier),
             QStringLiteral("view_zoom_in"));
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_Left,
                                 Qt::ControlModifier | Qt::AltModifier),
             QStringLiteral("focus_prev_column"));

    // Plain terminal keys must NOT match.
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_C, Qt::ControlModifier), QString());
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_D, Qt::ControlModifier), QString());
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_B, Qt::AltModifier), QString());

    // Alt+1..9 MUST be disabled by default (single tab).
    QVERIFY(!reg.multiTabEnabled());
    QVERIFY(!reg.isEnabled(QStringLiteral("goto_tab_1")));
    QVERIFY(!reg.isEnabled(QStringLiteral("goto_tab_last")));
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_1, Qt::AltModifier), QString());
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_9, Qt::AltModifier), QString());

    // Enable multi-tab: Alt+1..9 must now match.
    reg.setMultiTabEnabled(true);
    QVERIFY(reg.isEnabled(QStringLiteral("goto_tab_1")));
    QVERIFY(reg.isEnabled(QStringLiteral("goto_tab_last")));
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_1, Qt::AltModifier),
             QStringLiteral("goto_tab_1"));
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_8, Qt::AltModifier),
             QStringLiteral("goto_tab_8"));
    QCOMPARE(reg.matchesKeyEvent(Qt::Key_9, Qt::AltModifier),
             QStringLiteral("goto_tab_last"));

    // Triggering a checkable action toggles state and emits actionTriggered.
    QSignalSpy triggerSpy(&reg, &ActionRegistry::actionTriggered);
    QVERIFY(reg.triggerAction(QStringLiteral("toggle_sidebar")));
    QVERIFY(reg.isChecked(QStringLiteral("toggle_sidebar")));
    QCOMPARE(triggerSpy.count(), 1);
    QCOMPARE(triggerSpy.first().first().toString(),
             QStringLiteral("toggle_sidebar"));
  }

  void testShortcutPersistenceAndAmbiguityDetection() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString cfgPath = tmp.filePath(QStringLiteral("khosttyrc"));

    {
      auto shared = KSharedConfig::openConfig(cfgPath, KConfig::SimpleConfig);
      ActionRegistry reg(shared);

      reg.setShortcutStrings(QStringLiteral("new_tab"),
                             {QStringLiteral("Ctrl+Alt+T")});
      reg.setShortcutStrings(QStringLiteral("edit_find"), {});
      reg.saveShortcuts();
    }

    {
      auto shared = KSharedConfig::openConfig(cfgPath, KConfig::SimpleConfig);
      ActionRegistry reloaded(shared);
      QCOMPARE(reloaded.matchesKeyEvent(Qt::Key_T,
                                        Qt::ControlModifier | Qt::AltModifier),
               QStringLiteral("new_tab"));
      QCOMPARE(reloaded.matchesKeyEvent(
                   Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier),
               QString());
      QVERIFY(reloaded.shortcutsForAction(QStringLiteral("edit_find")).isEmpty());

      // Introduce an intentional conflict and verify detection.
      reloaded.setShortcutStrings(QStringLiteral("new_window"),
                                  {QStringLiteral("Ctrl+Alt+T")});
      QVERIFY(reloaded.hasAmbiguousShortcuts());

      reloaded.resetAllShortcuts();
      QVERIFY(!reloaded.hasAmbiguousShortcuts());
      QCOMPARE(reloaded.matchesKeyEvent(
                   Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier),
               QStringLiteral("new_tab"));
    }
  }

  void testFuzzyFiltering() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    auto shared = KSharedConfig::openConfig(
        tmp.filePath(QStringLiteral("khosttyrc")), KConfig::SimpleConfig);
    ActionRegistry reg(shared);

    const QVariantList all = reg.filterActions(QString());
    QVERIFY(all.size() >= 25);

    const QVariantList splitHits = reg.filterActions(QStringLiteral("splt rgt"));
    QVERIFY(!splitHits.isEmpty());
    QCOMPARE(splitHits.first().toMap().value(QStringLiteral("id")).toString(),
             QStringLiteral("new_split_right"));

    const QVariantList noHits =
        reg.filterActions(QStringLiteral("zzzznonexistent"));
    QVERIFY(noHits.isEmpty());

    QVERIFY(ActionRegistry::fuzzyScore(QStringLiteral("nt"),
                                       QStringLiteral("New Tab")) >
            ActionRegistry::fuzzyScore(QStringLiteral("nt"),
                                       QStringLiteral("Next Tab")));
  }
};

QTEST_MAIN(TestConfigActions)
#include "test_config_actions.moc"
