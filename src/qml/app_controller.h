#pragma once

#include "config/action_registry.h"
#include "config/color_scheme.h"
#include "config/khostty_config.h"
#include "model/sidebar_model.h"
#include "model/workspace_model.h"
#include "qml/app_menu_watcher.h"
#include "qml/blur_helper.h"

#include <QColor>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QQuickWindow>
#include <QShortcut>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <memory>

namespace khostty {
class ActionRegistry;
class KhosttyConfig;
}

namespace khostty::model {
class SidebarModel;
class WorklaneModel;
class WorkspaceModel;
}

namespace khostty::vt {
class TerminalSession;
}

namespace khostty::qml {

/**
 * Per-window controller binding KhosttyConfig, ActionRegistry, AppMenuWatcher,
 * BlurHelper, WorkspaceModel, SidebarModel, and the single-owner QShortcut table
 * to a QQuickWindow.
 */
class AppController : public QObject {
    Q_OBJECT

    Q_PROPERTY(khostty::KhosttyConfig* config READ config CONSTANT)
    Q_PROPERTY(khostty::ActionRegistry* actions READ actions CONSTANT)
    Q_PROPERTY(khostty::qml::AppMenuWatcher* appMenuWatcher READ appMenuWatcher CONSTANT)
    Q_PROPERTY(khostty::model::WorkspaceModel* workspace READ workspace CONSTANT)
    Q_PROPERTY(khostty::model::SidebarModel* sidebar READ sidebar CONSTANT)

    Q_PROPERTY(QString windowTitle READ windowTitle NOTIFY windowTitleChanged)
    Q_PROPERTY(int tabCount READ tabCount NOTIFY tabCountChanged)
    Q_PROPERTY(quint64 activePaneId READ activePaneId NOTIFY activePaneChanged)
    Q_PROPERTY(bool sidebarVisible READ sidebarVisible WRITE setSidebarVisible NOTIFY sidebarVisibleChanged)
    Q_PROPERTY(bool menuBarVisible READ menuBarVisible NOTIFY menuBarVisibleChanged)

    // Theme & font resolved properties
    Q_PROPERTY(QColor defaultForeground READ defaultForeground NOTIFY themeChanged)
    Q_PROPERTY(QColor defaultBackground READ defaultBackground NOTIFY themeChanged)
    Q_PROPERTY(QColor cursorColor READ cursorColor NOTIFY themeChanged)
    Q_PROPERTY(QColor selectionColor READ selectionColor NOTIFY themeChanged)
    Q_PROPERTY(QColor accentColor READ accentColor NOTIFY themeChanged)
    Q_PROPERTY(bool isDark READ isDark NOTIFY themeChanged)
    Q_PROPERTY(QStringList availableColorSchemes READ availableColorSchemes CONSTANT)
    Q_PROPERTY(QVariantList availableColorSchemePreviews READ availableColorSchemePreviews NOTIFY themeChanged)
    Q_PROPERTY(QString effectiveFontFamily READ effectiveFontFamily NOTIFY fontChanged)
    Q_PROPERTY(double effectiveFontSize READ effectiveFontSize NOTIFY fontChanged)
    Q_PROPERTY(double zoomDelta READ zoomDelta NOTIFY fontChanged)

    // Overlay state
    Q_PROPERTY(bool searchVisible READ searchVisible WRITE setSearchVisible NOTIFY searchVisibleChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery NOTIFY searchStateChanged)
    Q_PROPERTY(int searchMatchCount READ searchMatchCount NOTIFY searchStateChanged)
    Q_PROPERTY(int searchSelectedIndex READ searchSelectedIndex NOTIFY searchStateChanged)
    Q_PROPERTY(bool paletteVisible READ paletteVisible WRITE setPaletteVisible NOTIFY paletteVisibleChanged)
    Q_PROPERTY(bool preferencesVisible READ preferencesVisible WRITE setPreferencesVisible NOTIFY preferencesVisibleChanged)
    Q_PROPERTY(int preferencesTab READ preferencesTab WRITE setPreferencesTab NOTIFY preferencesTabChanged)

    // Security confirmation dialog (unsafe paste & OSC 52 clipboard read)
    Q_PROPERTY(bool confirmDialogVisible READ confirmDialogVisible NOTIFY confirmDialogChanged)
    Q_PROPERTY(QString confirmDialogTitle READ confirmDialogTitle NOTIFY confirmDialogChanged)
    Q_PROPERTY(QString confirmDialogMessage READ confirmDialogMessage NOTIFY confirmDialogChanged)
    Q_PROPERTY(QString confirmDialogDetail READ confirmDialogDetail NOTIFY confirmDialogChanged)
    Q_PROPERTY(QString confirmDialogAcceptText READ confirmDialogAcceptText NOTIFY confirmDialogChanged)

    // Diagnostics / test helper
    Q_PROPERTY(int activeShortcutCount READ activeShortcutCount NOTIFY shortcutsRebuilt)

public:
    explicit AppController(QObject* parent = nullptr);
    AppController(khostty::KhosttyConfig* sharedConfig,
                  khostty::ActionRegistry* sharedActions,
                  AppMenuWatcher* sharedAppMenuWatcher,
                  bool spawnPtys = true,
                  QObject* parent = nullptr);
    ~AppController() override;

    [[nodiscard]] khostty::KhosttyConfig* config() const { return m_config; }
    [[nodiscard]] khostty::ActionRegistry* actions() const { return m_actions; }
    [[nodiscard]] AppMenuWatcher* appMenuWatcher() const { return m_appMenuWatcher; }
    [[nodiscard]] khostty::model::WorkspaceModel* workspace() const { return m_workspace; }
    [[nodiscard]] khostty::model::SidebarModel* sidebar() const { return m_sidebar; }

    Q_INVOKABLE void attachWindow(QQuickWindow* window);

    [[nodiscard]] QString windowTitle() const { return m_windowTitle; }
    [[nodiscard]] int tabCount() const;
    [[nodiscard]] quint64 activePaneId() const;
    [[nodiscard]] bool sidebarVisible() const { return m_sidebarVisible; }
    void setSidebarVisible(bool visible);
    [[nodiscard]] bool menuBarVisible() const;

    [[nodiscard]] QColor defaultForeground() const { return m_scheme.fg; }
    [[nodiscard]] QColor defaultBackground() const { return m_scheme.bg; }
    [[nodiscard]] QColor cursorColor() const { return m_scheme.cursor; }
    [[nodiscard]] QColor selectionColor() const { return m_scheme.selectionBg; }
    [[nodiscard]] QColor accentColor() const { return m_accentColor; }
    [[nodiscard]] bool isDark() const { return m_scheme.isDark(); }
    [[nodiscard]] QStringList availableColorSchemes() const;
    [[nodiscard]] QVariantList availableColorSchemePreviews() const;
    [[nodiscard]] QString effectiveFontFamily() const;
    [[nodiscard]] double effectiveFontSize() const;
    [[nodiscard]] double zoomDelta() const { return m_zoomDelta; }

    [[nodiscard]] bool searchVisible() const { return m_searchVisible; }
    void setSearchVisible(bool visible);
    [[nodiscard]] QString searchQuery() const { return m_searchQuery; }
    [[nodiscard]] int searchMatchCount() const { return m_searchMatchCount; }
    [[nodiscard]] int searchSelectedIndex() const { return m_searchSelectedIndex; }

    [[nodiscard]] bool paletteVisible() const { return m_paletteVisible; }
    void setPaletteVisible(bool visible);

    [[nodiscard]] bool preferencesVisible() const { return m_preferencesVisible; }
    void setPreferencesVisible(bool visible);
    [[nodiscard]] int preferencesTab() const { return m_preferencesTab; }
    void setPreferencesTab(int tab);

    [[nodiscard]] bool confirmDialogVisible() const { return !m_pendingConfirms.isEmpty(); }
    [[nodiscard]] QString confirmDialogTitle() const;
    [[nodiscard]] QString confirmDialogMessage() const;
    [[nodiscard]] QString confirmDialogDetail() const;
    [[nodiscard]] QString confirmDialogAcceptText() const;

    [[nodiscard]] int activeShortcutCount() const { return static_cast<int>(m_shortcuts.size()); }

    // Invokable operations for QML chrome & menus
    Q_INVOKABLE bool triggerAction(const QString& id);
    Q_INVOKABLE void copyFromActive();
    Q_INVOKABLE void pasteToActive();
    Q_INVOKABLE void clearActiveScrollback();
    Q_INVOKABLE void copyText(const QString& text);
    Q_INVOKABLE void openUrl(const QString& url);
    Q_INVOKABLE void openFileManager(quint64 paneId = 0);
    Q_INVOKABLE void startSearch(const QString& query);
    Q_INVOKABLE void searchNext();
    Q_INVOKABLE void searchPrevious();
    Q_INVOKABLE void endSearch();
    Q_INVOKABLE void confirmDialogAccept();
    Q_INVOKABLE void confirmDialogReject();
    Q_INVOKABLE bool hasActiveSelection() const;
    Q_INVOKABLE QString activeWorkingDirectory() const;
    Q_INVOKABLE bool canOpenFileManager(quint64 paneId = 0) const;
    Q_INVOKABLE QVariantList menuActionsForCategory(const QString& category) const;
    Q_INVOKABLE void requestFocusActiveTerminal();

    // Test / shutdown helpers
    Q_INVOKABLE bool requestWindowClose();

signals:
    void windowTitleChanged();
    void tabCountChanged();
    void activePaneChanged();
    void sidebarVisibleChanged(bool visible);
    void menuBarVisibleChanged();
    void themeChanged();
    void fontChanged();
    void searchVisibleChanged(bool visible);
    void searchStateChanged();
    void paletteVisibleChanged(bool visible);
    void preferencesVisibleChanged(bool visible);
    void preferencesTabChanged(int tab);
    void confirmDialogChanged();
    void shortcutsRebuilt();
    void newWindowRequested();
    void closeWindowRequested();
    void quitRequested();
    void focusActiveTerminalRequested();

private:
    enum class ConfirmKind {
        UnsafePaste,
        ClipboardRead,
    };

    struct PendingConfirm {
        ConfirmKind kind = ConfirmKind::UnsafePaste;
        std::weak_ptr<khostty::vt::TerminalSession> session;
        QString title;
        QString message;
        QString detail;
        QString acceptText;
        QString pasteText;
        quint64 requestId = 0;
        int clipboardLocation = 0;
    };

    void initModels(bool spawnPtys);
    void handleAction(const QString& id);
    void rebuildShortcuts();
    void syncShortcutStates();
    void refreshTheme();
    void applyThemeToSession(khostty::vt::TerminalSession* session);
    void applyThemeToAllSessions();
    void updateWindowTitle();
    void updateBlur();
    void updateSearchStateFromActive();
    void wireSessionSignals(const std::shared_ptr<khostty::vt::TerminalSession>& session);
    void enqueueConfirm(PendingConfirm item);
    [[nodiscard]] std::shared_ptr<khostty::vt::TerminalSession> activeSession() const;
    [[nodiscard]] std::shared_ptr<khostty::vt::TerminalSession> sessionByPane(quint64 paneId) const;
    [[nodiscard]] QString workingDirectoryForPane(quint64 paneId) const;
    void emitNotification(const QString& eventId, const QString& title, const QString& body);

    khostty::KhosttyConfig* m_config = nullptr;
    khostty::ActionRegistry* m_actions = nullptr;
    AppMenuWatcher* m_appMenuWatcher = nullptr;
    bool m_ownsConfig = false;
    bool m_ownsActions = false;
    bool m_ownsWatcher = false;

    khostty::model::WorkspaceModel* m_workspace = nullptr;
    khostty::model::SidebarModel* m_sidebar = nullptr;
    BlurHelper* m_blurHelper = nullptr;
    QPointer<QQuickWindow> m_window;

    QList<QPointer<QShortcut>> m_shortcuts;
    QHash<QString, QList<QPointer<QShortcut>>> m_shortcutsByAction;

    khostty::ColorScheme m_scheme{};
    QColor m_accentColor;
    QString m_windowTitle = QStringLiteral("Khostty");
    bool m_sidebarVisible = false;
    double m_zoomDelta = 0.0;

    bool m_searchVisible = false;
    QString m_searchQuery;
    int m_searchMatchCount = 0;
    int m_searchSelectedIndex = -1;

    bool m_paletteVisible = false;
    bool m_preferencesVisible = false;
    int m_preferencesTab = 0;

    QQueue<PendingConfirm> m_pendingConfirms;
};

} // namespace khostty::qml
