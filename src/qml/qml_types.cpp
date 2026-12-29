#include "qml/qml_types.h"

#include "config/action_registry.h"
#include "config/khostty_config.h"
#include "model/sidebar_model.h"
#include "model/worklane_model.h"
#include "model/workspace_model.h"
#include "qml/app_controller.h"
#include "qml/app_menu_watcher.h"
#include "qml/terminal_pane_item.h"

#include <QQmlEngine>

namespace khostty::qml {

void registerQmlTypes() {
    static bool registered = false;
    if (registered) {
        return;
    }
    registered = true;

    qmlRegisterType<TerminalPaneItem>("Khostty", 1, 0, "TerminalPaneItem");
    qmlRegisterUncreatableType<AppController>("Khostty", 1, 0, "AppController",
                                              QStringLiteral("Provided via context property"));
    qmlRegisterUncreatableType<AppMenuWatcher>("Khostty", 1, 0, "AppMenuWatcher",
                                               QStringLiteral("Owned by AppController"));
    qmlRegisterUncreatableType<khostty::KhosttyConfig>("Khostty", 1, 0, "KhosttyConfig",
                                                       QStringLiteral("Owned by AppController"));
    qmlRegisterUncreatableType<khostty::ActionRegistry>("Khostty", 1, 0, "ActionRegistry",
                                                        QStringLiteral("Owned by AppController"));
    qmlRegisterUncreatableType<khostty::model::WorkspaceModel>("Khostty", 1, 0, "WorkspaceModel",
                                                               QStringLiteral("Owned by AppController"));
    qmlRegisterUncreatableType<khostty::model::WorklaneModel>("Khostty", 1, 0, "WorklaneModel",
                                                              QStringLiteral("Owned by WorkspaceModel"));
    qmlRegisterUncreatableType<khostty::model::SidebarModel>("Khostty", 1, 0, "SidebarModel",
                                                             QStringLiteral("Owned by AppController"));
}

} // namespace khostty::qml
