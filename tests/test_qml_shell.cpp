#include "config/action_registry.h"
#include "config/khostty_config.h"
#include "model/sidebar_model.h"
#include "model/worklane_model.h"
#include "model/workspace_model.h"
#include "qml/app_controller.h"
#include "qml/app_menu_watcher.h"
#include "qml/blur_helper.h"
#include "qml/qml_types.h"
#include "qml/terminal_pane_item.h"
#include "vt/terminal_session.h"

#include <KConfig>
#include <KLocalizedString>
#include <KSharedConfig>
#include <QApplication>
#include <QFile>
#include <QPlatformSurfaceEvent>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSet>
#include <QSignalSpy>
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
        QVERIFY(helper.isWindowOpaque());
        helper.setBlurParameters(1.0, true);
        QVERIFY(!helper.shouldBlur());
        QVERIFY(helper.isWindowOpaque());
        helper.setBlurParameters(0.85, false);
        QVERIFY(!helper.shouldBlur());
        QVERIFY(!helper.isWindowOpaque());
        helper.setBlurParameters(0.85, true);
        QVERIFY(helper.shouldBlur());
        QVERIFY(!helper.isWindowOpaque());

        // Redundant Expose/Show events on a live window must not re-apply blur.
        QQuickWindow win;
        win.resize(320, 200);
        win.show();
        QCoreApplication::processEvents();
        helper.setWindow(&win);
        const uint64_t afterAttach = helper.blurApplyCount();
        QEvent showEv(QEvent::Show);
        QCoreApplication::sendEvent(&win, &showEv);
        QCoreApplication::sendEvent(&win, &showEv);
#ifdef KHOSTTY_HAS_KWINDOWSYSTEM
        QVERIFY(afterAttach >= 1);
#endif
        QCOMPARE(helper.blurApplyCount(), afterAttach);

        // Changing blur state DOES re-apply once.
        helper.setBlurParameters(1.0, true);
#ifdef KHOSTTY_HAS_KWINDOWSYSTEM
        QCOMPARE(helper.blurApplyCount(), afterAttach + 1);
#endif
        // PlatformSurface recreated clears cache and re-applies cleanly.
        QPlatformSurfaceEvent createdEv(QPlatformSurfaceEvent::SurfaceCreated);
        QCoreApplication::sendEvent(&win, &createdEv);
#ifdef KHOSTTY_HAS_KWINDOWSYSTEM
        QCOMPARE(helper.blurApplyCount(), afterAttach + 2);
#endif
        win.close();
    }

    void testMainWindowColorOpacityToggle() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto sharedCfg = KSharedConfig::openConfig(tmp.filePath(QStringLiteral("khosttyrc")),
                                                   KConfig::SimpleConfig);
        khostty::KhosttyConfig cfg(sharedCfg);
        khostty::ActionRegistry actions(sharedCfg);
        AppMenuWatcher watcher;
        watcher.setAvailableOverride(true);
        AppController ctrl(&cfg, &actions, &watcher, /*spawnPtys=*/false);

        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("appController"), &ctrl);
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Khostty/MainWindow.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window != nullptr);

        cfg.setBackgroundOpacity(1.0);
        QCoreApplication::processEvents();
        QCOMPARE(window->color().alpha(), 255);
        QCOMPARE(window->color(), ctrl.defaultBackground());

        cfg.setBackgroundOpacity(0.8);
        QCoreApplication::processEvents();
        QCOMPARE(window->color().alpha(), 0);

        cfg.setBackgroundOpacity(1.0);
        QCoreApplication::processEvents();
        QCOMPARE(window->color().alpha(), 255);
        QCOMPARE(window->color(), ctrl.defaultBackground());

        window->close();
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

    void testSplitPaneChurnFocusStickinessAndHiddenSidebar() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto sharedCfg = KSharedConfig::openConfig(tmp.filePath(QStringLiteral("khosttyrc")),
                                                   KConfig::SimpleConfig);
        khostty::KhosttyConfig cfg(sharedCfg);
        khostty::ActionRegistry actions(sharedCfg);
        AppMenuWatcher watcher;
        watcher.setAvailableOverride(false);

        AppController ctrl(&cfg, &actions, &watcher, /*spawnPtys=*/false);
        ctrl.workspace()->setSessionFactory([](const QString&) {
            return khostty::vt::TerminalSession::create(nullptr, 80, 24, 9, 18);
        });
        ctrl.workspace()->createTab(QString(), tmp.path());
        ctrl.workspace()->closeTab(0);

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
        QCoreApplication::processEvents();

        QVERIFY(!ctrl.sidebarVisible());
        QVERIFY(ctrl.triggerAction(QStringLiteral("new_split_right")));
        QVERIFY(ctrl.triggerAction(QStringLiteral("new_split_down")));
        QCoreApplication::processEvents();

        auto* wl = ctrl.workspace()->currentWorklane();
        QVERIFY(wl != nullptr);
        const QList<quint64> paneIds = wl->allPaneIds();
        QCOMPARE(paneIds.size(), 3);
        for (quint64 pid : paneIds) {
            QVERIFY(wl->sessionForPane(pid) != nullptr);
        }

        QSignalSpy sidebarResetSpy(ctrl.sidebar(), &QAbstractItemModel::modelReset);
        QSignalSpy sidebarRebuiltSpy(ctrl.sidebar(), &khostty::model::SidebarModel::rebuilt);

        int created = 0;
        int destroyed = 0;
        QSet<QObject*> hooked;
        QList<QMetaObject::Connection> conns;
        bool active = true;

        std::function<void(QQuickItem*)> attachHooks;
        attachHooks = [&](QQuickItem* item) {
            if (!active || !item || hooked.contains(item)) {
                return;
            }
            hooked.insert(item);
            const bool isPane = (qobject_cast<TerminalPaneItem*>(item) != nullptr);
            if (isPane) {
                ++created;
            }
            conns.append(connect(item, &QObject::destroyed, this, [&, item, isPane]() {
                if (!active) {
                    return;
                }
                hooked.remove(item);
                if (isPane) {
                    ++destroyed;
                }
            }));
            conns.append(connect(item, &QQuickItem::childrenChanged, this, [&, item]() {
                if (!active) {
                    return;
                }
                for (QQuickItem* child : item->childItems()) {
                    attachHooks(child);
                }
            }));
            for (QQuickItem* child : item->childItems()) {
                attachHooks(child);
            }
        };
        attachHooks(window->contentItem());
        const int createdBase = created;
        const int destroyedBase = destroyed;

        // 20 OSC 2+7 prompt updates must cause 0 pane churn and 0 hidden sidebar resets.
        for (int i = 0; i < 20; ++i) {
            const quint64 pid = paneIds[i % paneIds.size()];
            auto sess = wl->sessionForPane(pid);
            QVERIFY(sess != nullptr);
            const QByteArray osc = QStringLiteral("\x1b]2;prompt-%1\x07\x1b]7;file://localhost/tmp/dir-%1\x07")
                                       .arg(i)
                                       .toUtf8();
            sess->processVtBytes(osc);
            QCoreApplication::processEvents();
            attachHooks(window->contentItem());
        }
        QCOMPARE(created - createdBase, 0);
        QCOMPARE(destroyed - destroyedBase, 0);
        QCOMPARE(sidebarResetSpy.count(), 0);
        QCOMPARE(sidebarRebuiltSpy.count(), 0);

        // setActivePane must stick on all 3 panes with 0 churn and 0 hidden sidebar resets.
        QSet<quint64> seenActive;
        for (int i = 0; i < 18; ++i) {
            const quint64 target = paneIds[(i + 1) % paneIds.size()];
            wl->setActivePane(target);
            QCOMPARE(wl->activePaneId(), target);
            QCoreApplication::processEvents();
            QCOMPARE(wl->activePaneId(), target);
            seenActive.insert(wl->activePaneId());
            attachHooks(window->contentItem());
        }
        QCOMPARE(seenActive.size(), 3);
        QCOMPARE(created - createdBase, 0);
        QCOMPARE(destroyed - destroyedBase, 0);
        QCOMPARE(sidebarResetSpy.count(), 0);
        QCOMPARE(sidebarRebuiltSpy.count(), 0);

        // Toggling sidebar visible rebuilds once with up-to-date rows.
        QVERIFY(ctrl.triggerAction(QStringLiteral("toggle_sidebar")));
        QVERIFY(ctrl.sidebarVisible());
        QCOMPARE(sidebarResetSpy.count(), 1);
        QCOMPARE(sidebarRebuiltSpy.count(), 1);
        QCOMPARE(ctrl.sidebar()->tabRowCount(), 1);
        QCOMPARE(ctrl.sidebar()->laneRowCount(), 3);

        QVERIFY2(captured.isEmpty(), qPrintable(captured.join(QLatin1Char('\n'))));

        active = false;
        for (const auto& c : conns) {
            disconnect(c);
        }
        window->close();
    }

    void testColdDialogsAndSidebarAreLazyLoaded() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto sharedCfg = KSharedConfig::openConfig(tmp.filePath(QStringLiteral("khosttyrc")),
                                                   KConfig::SimpleConfig);
        khostty::KhosttyConfig cfg(sharedCfg);
        khostty::ActionRegistry actions(sharedCfg);
        AppMenuWatcher watcher;
        watcher.setAvailableOverride(false);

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
        QCoreApplication::processEvents();

        auto* sidebarLoader = window->findChild<QObject*>(QStringLiteral("sidebarLoader"));
        auto* paletteLoader = window->findChild<QObject*>(QStringLiteral("commandPaletteLoader"));
        auto* prefsLoader = window->findChild<QObject*>(QStringLiteral("preferencesDialogLoader"));
        auto* confirmLoader = window->findChild<QObject*>(QStringLiteral("pasteConfirmDialogLoader"));
        QVERIFY(sidebarLoader != nullptr);
        QVERIFY(paletteLoader != nullptr);
        QVERIFY(prefsLoader != nullptr);
        QVERIFY(confirmLoader != nullptr);

        // On cold startup, none of the cold dialogs or hidden sidebar are instantiated.
        QCOMPARE(sidebarLoader->property("active").toBool(), false);
        QVERIFY(sidebarLoader->property("item").value<QObject*>() == nullptr);
        QCOMPARE(paletteLoader->property("active").toBool(), false);
        QVERIFY(paletteLoader->property("item").value<QObject*>() == nullptr);
        QCOMPARE(prefsLoader->property("active").toBool(), false);
        QVERIFY(prefsLoader->property("item").value<QObject*>() == nullptr);
        QCOMPARE(confirmLoader->property("active").toBool(), false);
        QVERIFY(confirmLoader->property("item").value<QObject*>() == nullptr);

        // Opening sidebar, command palette, and preferences instantiates them cleanly.
        QVERIFY(ctrl.triggerAction(QStringLiteral("toggle_sidebar")));
        QCoreApplication::processEvents();
        QCOMPARE(sidebarLoader->property("active").toBool(), true);
        QVERIFY(sidebarLoader->property("item").value<QObject*>() != nullptr);

        QVERIFY(ctrl.triggerAction(QStringLiteral("open_kcommand_bar")));
        QCoreApplication::processEvents();
        QCOMPARE(paletteLoader->property("active").toBool(), true);
        QVERIFY(paletteLoader->property("item").value<QObject*>() != nullptr);

        QVERIFY(ctrl.triggerAction(QStringLiteral("options_configure")));
        QCoreApplication::processEvents();
        QCOMPARE(prefsLoader->property("active").toBool(), true);
        auto* prefsItem = prefsLoader->property("item").value<QObject*>();
        QVERIFY(prefsItem != nullptr);
        QCOMPARE(prefsItem->property("visible").toBool(), true);

        QVERIFY2(captured.isEmpty(), qPrintable(captured.join(QLatin1Char('\n'))));
        window->close();
    }

    void testClosingSplitFocusesSurvivingPane() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto sharedCfg = KSharedConfig::openConfig(tmp.filePath(QStringLiteral("khosttyrc")),
                                                   KConfig::SimpleConfig);
        khostty::KhosttyConfig cfg(sharedCfg);
        khostty::ActionRegistry actions(sharedCfg);
        AppMenuWatcher watcher;
        watcher.setAvailableOverride(false);

        AppController ctrl(&cfg, &actions, &watcher, /*spawnPtys=*/false);
        ctrl.workspace()->setSessionFactory([](const QString&) {
            return khostty::vt::TerminalSession::create(nullptr, 80, 24, 9, 18);
        });
        ctrl.workspace()->createTab(QString(), tmp.path());
        ctrl.workspace()->closeTab(0);

        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("appController"), &ctrl);
        engine.load(QUrl(QStringLiteral("qrc:/qt/qml/Khostty/MainWindow.qml")));
        QVERIFY2(!engine.rootObjects().isEmpty(), "MainWindow.qml failed to load");
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window != nullptr);
        QCoreApplication::processEvents();

        QVERIFY(ctrl.triggerAction(QStringLiteral("new_split_right")));
        QCoreApplication::processEvents();

        auto* wl = ctrl.workspace()->currentWorklane();
        QVERIFY(wl != nullptr);
        const QList<quint64> paneIds = wl->allPaneIds();
        QCOMPARE(paneIds.size(), 2);
        const quint64 firstPaneId = paneIds[0];
        const quint64 secondPaneId = paneIds[1];

        // Focus second pane, then close it via closePane() (exact Ctrl+D / childExited path).
        wl->setActivePane(secondPaneId);
        QCoreApplication::processEvents();
        QCOMPARE(wl->activePaneId(), secondPaneId);

        wl->closePane(secondPaneId);
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();

        QCOMPARE(wl->activePaneId(), firstPaneId);

        std::function<TerminalPaneItem*(QQuickItem*)> findPaneItem = [&](QQuickItem* root) -> TerminalPaneItem* {
            if (!root) {
                return nullptr;
            }
            if (auto* pane = qobject_cast<TerminalPaneItem*>(root)) {
                if (pane->paneId() == firstPaneId) {
                    return pane;
                }
            }
            for (QQuickItem* child : root->childItems()) {
                if (auto* found = findPaneItem(child)) {
                    return found;
                }
            }
            return nullptr;
        };

        auto* survivingPane = findPaneItem(window->contentItem());
        QVERIFY(survivingPane != nullptr);
        auto* focusItem = window->activeFocusItem();
        QVERIFY(focusItem != nullptr);
        bool focusInsideSurvivingPane = false;
        for (QQuickItem* cur = focusItem; cur != nullptr; cur = cur->parentItem()) {
            if (cur == survivingPane) {
                focusInsideSurvivingPane = true;
                break;
            }
        }
        QVERIFY2(focusInsideSurvivingPane, "Surviving pane did not receive keyboard focus after closePane()");

        window->close();
    }
};

QTEST_MAIN(TestQmlShell)
#include "test_qml_shell.moc"
