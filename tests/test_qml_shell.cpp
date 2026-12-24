#include "config/action_registry.h"
#include "config/khostty_config.h"
#include "model/worklane_model.h"
#include "model/workspace_model.h"
#include "qml/app_controller.h"
#include "qml/app_menu_watcher.h"
#include "qml/blur_helper.h"
#include "qml/qml_types.h"
#include "vt/terminal_session.h"

#include <KConfig>
#include <KLocalizedString>
#include <KSharedConfig>
#include <QApplication>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

using namespace khostty::qml;

namespace {
QStringList* g_capturedWarnings = nullptr;
QtMessageHandler g_prevHandler = nullptr;

void capturingMessageHandler(QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
    if (g_capturedWarnings && (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)) {
        if (msg.contains(QStringLiteral("Ambiguous shortcut overload")) ||
            msg.contains(QStringLiteral("ReferenceError")) ||
            msg.contains(QStringLiteral("TypeError")) ||
            msg.contains(QStringLiteral("QQmlApplicationEngine failed")) ||
            msg.contains(QStringLiteral("is not a type"))) {
            g_capturedWarnings->append(msg);
        }
    }
    if (g_prevHandler) {
        g_prevHandler(type, ctx, msg);
    }
}
} // namespace

class TestQmlShell : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        KLocalizedString::setApplicationDomain("khostty");
        registerQmlTypes();
    }

    void testAppMenuWatcherAndMenuBarDefaults() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto sharedCfg = KSharedConfig::openConfig(tmp.filePath(QStringLiteral("khosttyrc")),
                                                   KConfig::SimpleConfig);
        khostty::KhosttyConfig cfg(sharedCfg);
        khostty::ActionRegistry actions(sharedCfg);
        AppMenuWatcher watcher;

        // Default config shows menu bar when Global Menu registrar is absent.
        QVERIFY(cfg.showMenuBar());
        watcher.setAvailableOverride(false);
        QVERIFY(!watcher.appMenuAvailable());

        AppController ctrl(&cfg, &actions, &watcher, /*spawnPtys=*/false);
        QVERIFY(ctrl.menuBarVisible());

        // When Plasma Global Menu registrar is present, in-window MenuBar hides.
        watcher.setAvailableOverride(true);
        QVERIFY(!ctrl.menuBarVisible());

        // When registrar disappears, in-window MenuBar reappears (showMenuBar == true).
        watcher.setAvailableOverride(false);
        QVERIFY(ctrl.menuBarVisible());

        // User toggle hides it even without registrar.
        QVERIFY(ctrl.triggerAction(QStringLiteral("options_show_menubar")));
        QVERIFY(!cfg.showMenuBar());
        QVERIFY(!ctrl.menuBarVisible());
    }

    void testBlurHelperPredicate() {
        BlurHelper helper;
        helper.setBlurParameters(1.0, false);
        QVERIFY(!helper.shouldBlur());
        helper.setBlurParameters(1.0, true);
        QVERIFY(!helper.shouldBlur());
        helper.setBlurParameters(0.85, false);
        QVERIFY(!helper.shouldBlur());
        helper.setBlurParameters(0.85, true);
        QVERIFY(helper.shouldBlur());
    }

    void testMainWindowLoadsWithoutErrorsOrAmbiguousShortcuts() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto sharedCfg = KSharedConfig::openConfig(tmp.filePath(QStringLiteral("khosttyrc")),
                                                   KConfig::SimpleConfig);
        khostty::KhosttyConfig cfg(sharedCfg);
        khostty::ActionRegistry actions(sharedCfg);
        AppMenuWatcher watcher;
        watcher.setAvailableOverride(false);

        QVERIFY(!actions.hasAmbiguousShortcuts());

        AppController ctrl(&cfg, &actions, &watcher, /*spawnPtys=*/false);

        QStringList captured;
        g_capturedWarnings = &captured;
        g_prevHandler = qInstallMessageHandler(capturingMessageHandler);

        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("appController"), &ctrl);
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Khostty/MainWindow.qml")));

        qInstallMessageHandler(g_prevHandler);
        g_capturedWarnings = nullptr;

        QVERIFY2(!engine.rootObjects().isEmpty(), "MainWindow.qml failed to load");
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window != nullptr);

        QVERIFY2(captured.isEmpty(), qPrintable(captured.join(QLatin1Char('\n'))));
        QVERIFY(ctrl.activeShortcutCount() > 0);
        QCOMPARE(ctrl.tabCount(), 1);
        QVERIFY(ctrl.menuBarVisible());

        // Exercise core action wiring without PTYs
        QVERIFY(ctrl.triggerAction(QStringLiteral("new_tab")));
        QCOMPARE(ctrl.tabCount(), 2);
        QVERIFY(ctrl.triggerAction(QStringLiteral("new_split_right")));
        QCOMPARE(ctrl.workspace()->currentWorklane()->columnCount(), 2);
        QVERIFY(ctrl.triggerAction(QStringLiteral("new_split_down")));
        QCOMPARE(ctrl.workspace()->currentWorklane()->paneCount(), 3);
        QVERIFY(ctrl.triggerAction(QStringLiteral("toggle_split_zoom")));
        QVERIFY(ctrl.workspace()->currentWorklane()->zoomedPaneId() != 0);
        QVERIFY(ctrl.triggerAction(QStringLiteral("toggle_split_zoom")));
        QCOMPARE(ctrl.workspace()->currentWorklane()->zoomedPaneId(), 0ULL);
        QVERIFY(ctrl.triggerAction(QStringLiteral("equalize_splits")));
        QVERIFY(ctrl.triggerAction(QStringLiteral("toggle_sidebar")));
        QVERIFY(ctrl.sidebarVisible());
        QVERIFY(ctrl.triggerAction(QStringLiteral("open_kcommand_bar")));
        QVERIFY(ctrl.paletteVisible());
        QVERIFY(ctrl.triggerAction(QStringLiteral("edit_find")));
        QVERIFY(ctrl.searchVisible());
        QVERIFY(ctrl.triggerAction(QStringLiteral("view_zoom_in")));
        const double zoomed = ctrl.effectiveFontSize();
        QVERIFY(ctrl.triggerAction(QStringLiteral("view_zoom_out")));
        QCOMPARE(ctrl.effectiveFontSize(), zoomed - 1.0);
        QVERIFY(ctrl.triggerAction(QStringLiteral("view_zoom_reset")));
        QCOMPARE(ctrl.zoomDelta(), 0.0);

        window->close();
    }

    void testShaderResourcesEmbedded() {
        for (const char* path : {
                 ":/khostty/shaders/cell_bg.vert.qsb",
                 ":/khostty/shaders/cell_bg.frag.qsb",
                 ":/khostty/shaders/cell_text.vert.qsb",
                 ":/khostty/shaders/cell_text.frag.qsb",
             }) {
            QVERIFY2(QFile::exists(QString::fromLatin1(path)), path);
        }
    }

    void testAllActionTitlesHaveNoMnemonics() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto sharedCfg = KSharedConfig::openConfig(tmp.filePath(QStringLiteral("khosttyrc")),
                                                   KConfig::SimpleConfig);
        khostty::ActionRegistry actions(sharedCfg);
        for (const QString& id : actions.allActionIds()) {
            const auto* entry = actions.action(id);
            QVERIFY(entry != nullptr);
            QVERIFY2(!entry->title.contains(QLatin1Char('&')),
                     qPrintable(QStringLiteral("Action %1 title contains '&': %2").arg(id, entry->title)));
        }
    }
};

QTEST_MAIN(TestQmlShell)
#include "test_qml_shell.moc"
