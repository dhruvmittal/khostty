#include "config/action_registry.h"
#include "config/khostty_config.h"
#include "qml/app_controller.h"
#include "qml/app_menu_watcher.h"
#include "qml/qml_types.h"
#include "vt/pty_manager.h"

#include <KAboutData>
#include <KLocalizedString>

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QList>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QUrl>

#include <functional>
#include <memory>

namespace {

struct WindowInstance {
    std::unique_ptr<khostty::qml::AppController> controller;
    std::unique_ptr<QQmlApplicationEngine> engine;
};

} // namespace

int main(int argc, char* argv[]) {
    QQuickWindow::setDefaultAlphaBuffer(true);

    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    }

    QApplication app(argc, argv);
    KLocalizedString::setApplicationDomain("khostty");

    KAboutData aboutData(
        QStringLiteral("khostty"),
        i18n("Khostty"),
        QStringLiteral("0.3.0"),
        i18n("A native KDE Plasma 6 terminal emulator powered by libghostty-vt"),
        KAboutLicense::MIT,
        i18n("(c) 2026 Khostty Developers")
    );
    aboutData.setDesktopFileName(QStringLiteral("com.github.khostty"));
    KAboutData::setApplicationData(aboutData);
    QApplication::setDesktopFileName(QStringLiteral("com.github.khostty"));
    QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("utilities-terminal")));

    QCommandLineParser parser;
    aboutData.setupCommandLine(&parser);
    parser.process(app);
    aboutData.processCommandLine(&parser);

    khostty::qml::registerQmlTypes();

    khostty::KhosttyConfig sharedConfig;
    khostty::ActionRegistry sharedActions(sharedConfig.sharedConfig());
    khostty::qml::AppMenuWatcher sharedMenuWatcher;

    QList<std::shared_ptr<WindowInstance>> windows;

    std::function<bool()> openWindow;
    openWindow = [&]() -> bool {
        auto inst = std::make_shared<WindowInstance>();
        inst->controller = std::make_unique<khostty::qml::AppController>(
            &sharedConfig, &sharedActions, &sharedMenuWatcher, /*spawnPtys=*/true);
        inst->engine = std::make_unique<QQmlApplicationEngine>();
        inst->engine->rootContext()->setContextProperty(
            QStringLiteral("appController"), inst->controller.get());

        QObject::connect(inst->controller.get(), &khostty::qml::AppController::newWindowRequested,
                         &app, [&openWindow]() { openWindow(); });
        QObject::connect(inst->controller.get(), &khostty::qml::AppController::quitRequested,
                         &app, &QCoreApplication::quit);

        inst->engine->load(QUrl(QStringLiteral("qrc:/qt/qml/Khostty/MainWindow.qml")));
        if (inst->engine->rootObjects().isEmpty()) {
            qCritical("Failed to load Khostty QML shell (MainWindow.qml).");
            return false;
        }

        auto* window = qobject_cast<QQuickWindow*>(inst->engine->rootObjects().first());
        if (window) {
            QObject::connect(window, &QObject::destroyed, &app, [&windows, inst]() {
                windows.removeAll(inst);
            });
        }

        windows.append(inst);
        return true;
    };

    if (!openWindow()) {
        khostty::vt::PtyManager::instance().shutdown();
        return 1;
    }

    const int exitCode = app.exec();
    windows.clear();
    khostty::vt::PtyManager::instance().shutdown();
    return exitCode;
}
