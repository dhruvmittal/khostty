#include "qml/app_controller.h"

#include "config/action_registry.h"
#include "config/khostty_config.h"
#include "model/sidebar_model.h"
#include "model/worklane_model.h"
#include "model/workspace_model.h"
#include "vt/pty_manager.h"
#include "vt/terminal_session.h"
#include "vt/url_scanner.h"

#include <KLocalizedString>
#include <KNotification>

#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPalette>
#include <QSet>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace khostty::qml {

namespace {
GhosttyColorRgb toGhosttyRgb(const QColor& c) {
    return GhosttyColorRgb{
        static_cast<uint8_t>(c.red()),
        static_cast<uint8_t>(c.green()),
        static_cast<uint8_t>(c.blue()),
    };
}
} // namespace

AppController::AppController(QObject* parent)
    : AppController(nullptr, nullptr, nullptr, true, parent) {}

AppController::AppController(khostty::KhosttyConfig* sharedConfig,
                             khostty::ActionRegistry* sharedActions,
                             AppMenuWatcher* sharedAppMenuWatcher,
                             bool spawnPtys,
                             QObject* parent)
    : QObject(parent) {
    if (sharedConfig) {
        m_config = sharedConfig;
    } else {
        m_config = new khostty::KhosttyConfig(this);
        m_ownsConfig = true;
    }

    if (sharedActions) {
        m_actions = sharedActions;
    } else {
        m_actions = new khostty::ActionRegistry(m_config->sharedConfig(), this);
        m_ownsActions = true;
    }

    if (sharedAppMenuWatcher) {
        m_appMenuWatcher = sharedAppMenuWatcher;
    } else {
        m_appMenuWatcher = new AppMenuWatcher(this);
        m_ownsWatcher = true;
    }

    m_blurHelper = new BlurHelper(nullptr, this);

    initModels(spawnPtys);
    refreshTheme();

    // Sync initial checkable states
    m_actions->setChecked(QStringLiteral("options_show_menubar"), m_config->showMenuBar());
    m_actions->setChecked(QStringLiteral("toggle_sidebar"), m_sidebarVisible);

    connect(m_actions, &khostty::ActionRegistry::actionTriggered,
            this, &AppController::handleAction);
    connect(m_actions, &khostty::ActionRegistry::shortcutsChanged,
            this, &AppController::rebuildShortcuts);
    connect(m_actions, &khostty::ActionRegistry::dataChanged, this,
            [this](const QModelIndex&, const QModelIndex&, const QList<int>& roles) {
                if (roles.isEmpty() || roles.contains(khostty::ActionRegistry::EnabledRole)) {
                    syncShortcutStates();
                }
            });

    connect(m_config, &khostty::KhosttyConfig::configChanged, this, [this]() {
        refreshTheme();
        emit fontChanged();
        emit menuBarVisibleChanged();
        m_actions->setChecked(QStringLiteral("options_show_menubar"), m_config->showMenuBar());
        updateBlur();
    });

    connect(m_appMenuWatcher, &AppMenuWatcher::appMenuAvailableChanged,
            this, &AppController::menuBarVisibleChanged);
}

AppController::~AppController() {
    for (QPointer<QShortcut>& sc : m_shortcuts) {
        if (sc) {
            delete sc.data();
        }
    }
    m_shortcuts.clear();
    m_shortcutsByAction.clear();
}

void AppController::initModels(bool spawnPtys) {
    m_workspace = new khostty::model::WorkspaceModel(this);
    m_workspace->setConfig(m_config);

    if (spawnPtys) {
        QPointer<AppController> self = this;
        m_workspace->setSessionFactory([self](const QString& initialDir) -> std::shared_ptr<khostty::vt::TerminalSession> {
            const QString cwd = (!initialDir.isEmpty() && QFileInfo(initialDir).isDir())
                                    ? initialDir
                                    : QDir::homePath();
            auto transport = khostty::vt::PtyManager::instance().spawnLocalPty(
                {}, {}, cwd, {}, 80, 24, 0, 0);
            if (!transport) {
                return nullptr;
            }
            auto session = khostty::vt::TerminalSession::create(std::move(transport), 80, 24, 9, 18);
            if (self && session) {
                self->applyThemeToSession(session.get());
                self->wireSessionSignals(session);
            }
            return session;
        });
    }

    m_sidebar = new khostty::model::SidebarModel(m_workspace, this);
    m_sidebar->setActive(m_sidebarVisible);

    connect(m_workspace, &khostty::model::WorkspaceModel::countChanged, this, [this](int count) {
        m_actions->setMultiTabEnabled(count > 1);
        emit tabCountChanged();
        updateWindowTitle();
    });
    connect(m_workspace, &khostty::model::WorkspaceModel::activePaneChanged, this, [this]() {
        emit activePaneChanged();
        updateSearchStateFromActive();
        updateWindowTitle();
    });
    connect(m_workspace, &khostty::model::WorkspaceModel::titleChanged,
            this, &AppController::updateWindowTitle);
    connect(m_workspace, &khostty::model::WorkspaceModel::empty,
            this, &AppController::closeWindowRequested);

    // Create initial tab
    m_workspace->createTab(QString(), QDir::homePath());
    m_actions->setMultiTabEnabled(m_workspace->count() > 1);
    updateWindowTitle();
}

void AppController::attachWindow(QQuickWindow* window) {
    if (m_window == window) {
        return;
    }
    m_window = window;
    m_blurHelper->setWindow(window);
    updateBlur();
    rebuildShortcuts();
}

int AppController::tabCount() const {
    return m_workspace ? m_workspace->count() : 0;
}

quint64 AppController::activePaneId() const {
    return m_workspace ? m_workspace->activePaneId() : 0;
}

void AppController::setSidebarVisible(bool visible) {
    if (m_sidebarVisible == visible) {
        return;
    }
    m_sidebarVisible = visible;
    if (m_sidebar) {
        m_sidebar->setActive(m_sidebarVisible);
    }
    m_actions->setChecked(QStringLiteral("toggle_sidebar"), m_sidebarVisible);
    emit sidebarVisibleChanged(m_sidebarVisible);
}

bool AppController::menuBarVisible() const {
    return !m_appMenuWatcher->appMenuAvailable() && m_config->showMenuBar();
}

QStringList AppController::availableColorSchemes() const {
    return khostty::ColorScheme::availableSchemeNames();
}

QVariantList AppController::availableColorSchemePreviews() const {
    QVariantList list;
    const QStringList names = khostty::ColorScheme::availableSchemeNames();
    list.reserve(names.size());
    for (const QString& name : names) {
        const khostty::ColorScheme s = khostty::ColorScheme::fromName(name);
        QVariantMap m;
        m.insert(QStringLiteral("name"), name);
        m.insert(QStringLiteral("bg"), s.bg);
        m.insert(QStringLiteral("fg"), s.fg);
        m.insert(QStringLiteral("accent"), s.ansi[4]);
        list.append(m);
    }
    return list;
}

QString AppController::effectiveFontFamily() const {
    return m_config->resolvedFontFamily();
}

double AppController::effectiveFontSize() const {
    return std::clamp(m_config->resolvedFontSize() + m_zoomDelta, 4.0, 128.0);
}

void AppController::setSearchVisible(bool visible) {
    if (m_searchVisible == visible) {
        return;
    }
    m_searchVisible = visible;
    emit searchVisibleChanged(m_searchVisible);
    if (!m_searchVisible) {
        endSearch();
        requestFocusActiveTerminal();
    }
}

void AppController::setPaletteVisible(bool visible) {
    if (m_paletteVisible == visible) {
        return;
    }
    m_paletteVisible = visible;
    emit paletteVisibleChanged(m_paletteVisible);
    if (!m_paletteVisible) {
        requestFocusActiveTerminal();
    }
}

void AppController::setPreferencesVisible(bool visible) {
    if (m_preferencesVisible == visible) {
        return;
    }
    m_preferencesVisible = visible;
    emit preferencesVisibleChanged(m_preferencesVisible);
    if (!m_preferencesVisible) {
        requestFocusActiveTerminal();
    }
}

void AppController::setPreferencesTab(int tab) {
    if (m_preferencesTab == tab) {
        return;
    }
    m_preferencesTab = tab;
    emit preferencesTabChanged(m_preferencesTab);
}

QString AppController::confirmDialogTitle() const {
    return m_pendingConfirms.isEmpty() ? QString() : m_pendingConfirms.head().title;
}

QString AppController::confirmDialogMessage() const {
    return m_pendingConfirms.isEmpty() ? QString() : m_pendingConfirms.head().message;
}

QString AppController::confirmDialogDetail() const {
    return m_pendingConfirms.isEmpty() ? QString() : m_pendingConfirms.head().detail;
}

QString AppController::confirmDialogAcceptText() const {
    return m_pendingConfirms.isEmpty() ? QString() : m_pendingConfirms.head().acceptText;
}

bool AppController::triggerAction(const QString& id) {
    return m_actions && m_actions->triggerAction(id);
}

void AppController::copyFromActive() {
    if (const auto sess = activeSession()) {
        const QString text = sess->selectedText();
        if (!text.isEmpty()) {
            copyText(text);
        }
    }
}

void AppController::pasteToActive() {
    const auto sess = activeSession();
    if (!sess) {
        return;
    }
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        const QString text = cb->text(QClipboard::Clipboard);
        if (!text.isEmpty()) {
            sess->pasteText(text, GHOSTTY_CLIPBOARD_LOCATION_STANDARD);
        }
    }
}

void AppController::clearActiveScrollback() {
    if (const auto sess = activeSession()) {
        sess->resetTerminal();
    }
}

void AppController::copyText(const QString& text) {
    if (QClipboard* cb = QGuiApplication::clipboard()) {
        cb->setText(text, QClipboard::Clipboard);
    }
}

void AppController::openUrl(const QString& url) {
    const QUrl parsed(url);
    if (khostty::vt::UrlScanner::isAllowedExternalUrl(parsed)) {
        QDesktopServices::openUrl(parsed);
    }
}

QString AppController::workingDirectoryForPane(quint64 paneId) const {
    if (!m_workspace) {
        return {};
    }
    khostty::model::WorklaneModel* wl = nullptr;
    if (paneId != 0) {
        const int tabIdx = m_workspace->tabIndexForPane(paneId);
        wl = m_workspace->worklaneAt(tabIdx);
    } else {
        wl = m_workspace->currentWorklane();
        paneId = m_workspace->activePaneId();
    }
    if (!wl || paneId == 0) {
        return {};
    }
    if (const auto sess = wl->sessionForPane(paneId)) {
        const QString pwd = sess->currentWorkingDirectory();
        if (!pwd.isEmpty()) {
            return pwd;
        }
    }
    return wl->panePwd(paneId);
}

QString AppController::activeWorkingDirectory() const {
    return workingDirectoryForPane(0);
}

bool AppController::canOpenFileManager(quint64 paneId) const {
    const QString dir = workingDirectoryForPane(paneId);
    if (dir.isEmpty()) {
        return false;
    }
    const QFileInfo fi(dir);
    return fi.exists() && fi.isDir();
}

void AppController::openFileManager(quint64 paneId) {
    const QString dir = workingDirectoryForPane(paneId);
    if (dir.isEmpty()) {
        return;
    }
    const QFileInfo fi(dir);
    if (fi.exists() && fi.isDir()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(fi.absoluteFilePath()));
    }
}

void AppController::startSearch(const QString& query) {
    m_searchQuery = query;
    if (const auto sess = activeSession()) {
        if (query.isEmpty()) {
            sess->endSearch();
        } else {
            sess->startSearch(query);
        }
    }
    updateSearchStateFromActive();
}

void AppController::searchNext() {
    if (const auto sess = activeSession()) {
        sess->searchNext();
    }
    updateSearchStateFromActive();
}

void AppController::searchPrevious() {
    if (const auto sess = activeSession()) {
        sess->searchPrevious();
    }
    updateSearchStateFromActive();
}

void AppController::endSearch() {
    if (const auto sess = activeSession()) {
        sess->endSearch();
    }
    m_searchMatchCount = 0;
    m_searchSelectedIndex = -1;
    emit searchStateChanged();
}

void AppController::confirmDialogAccept() {
    if (m_pendingConfirms.isEmpty()) {
        return;
    }
    const PendingConfirm item = m_pendingConfirms.dequeue();
    emit confirmDialogChanged();

    if (const auto sess = item.session.lock()) {
        if (item.kind == ConfirmKind::UnsafePaste) {
            sess->pasteTextConfirmed(item.pasteText,
                                     static_cast<GhosttyClipboardLocation>(item.clipboardLocation));
        } else if (item.kind == ConfirmKind::ClipboardRead) {
            QString text;
            if (QClipboard* cb = QGuiApplication::clipboard()) {
                const auto mode = (item.clipboardLocation == GHOSTTY_CLIPBOARD_LOCATION_SELECTION)
                                      ? QClipboard::Selection
                                      : QClipboard::Clipboard;
                text = cb->text(mode);
            }
            sess->completeClipboardRead(item.requestId, text);
        }
    }
    if (m_pendingConfirms.isEmpty()) {
        requestFocusActiveTerminal();
    }
}

void AppController::confirmDialogReject() {
    if (m_pendingConfirms.isEmpty()) {
        return;
    }
    const PendingConfirm item = m_pendingConfirms.dequeue();
    emit confirmDialogChanged();

    if (const auto sess = item.session.lock()) {
        if (item.kind == ConfirmKind::ClipboardRead) {
            sess->denyClipboardRead(item.requestId);
        }
    }
    if (m_pendingConfirms.isEmpty()) {
        requestFocusActiveTerminal();
    }
}

bool AppController::hasActiveSelection() const {
    const auto sess = activeSession();
    return sess && sess->hasSelection();
}

QVariantList AppController::menuActionsForCategory(const QString& category) const {
    return m_actions ? m_actions->actionsForCategory(category) : QVariantList{};
}

void AppController::requestFocusActiveTerminal() {
    emit focusActiveTerminalRequested();
}

bool AppController::requestWindowClose() {
    return true;
}

void AppController::handleAction(const QString& id) {
    // Only act on actions targeted at the active window (or single-window tests)
    if (m_window && QGuiApplication::focusWindow() &&
        QGuiApplication::focusWindow() != m_window.data()) {
        return;
    }

    auto* wl = m_workspace ? m_workspace->currentWorklane() : nullptr;

    if (id == QLatin1String("new_tab")) {
        if (m_workspace) {
            m_workspace->newTab();
            requestFocusActiveTerminal();
        }
    } else if (id == QLatin1String("new_window")) {
        emit newWindowRequested();
    } else if (id == QLatin1String("close_active")) {
        if (wl) {
            wl->closeActivePane();
            requestFocusActiveTerminal();
        }
    } else if (id == QLatin1String("close_tab")) {
        if (m_workspace) {
            m_workspace->closeCurrentTab();
            requestFocusActiveTerminal();
        }
    } else if (id == QLatin1String("close_window")) {
        emit closeWindowRequested();
    } else if (id == QLatin1String("file_quit")) {
        emit quitRequested();
    } else if (id == QLatin1String("edit_copy")) {
        copyFromActive();
    } else if (id == QLatin1String("edit_paste")) {
        pasteToActive();
    } else if (id == QLatin1String("edit_find")) {
        setSearchVisible(true);
    } else if (id == QLatin1String("clear_scrollback")) {
        clearActiveScrollback();
    } else if (id == QLatin1String("view_zoom_in")) {
        m_zoomDelta = std::min(m_zoomDelta + 1.0, 64.0);
        emit fontChanged();
    } else if (id == QLatin1String("view_zoom_out")) {
        m_zoomDelta = std::max(m_zoomDelta - 1.0, -32.0);
        emit fontChanged();
    } else if (id == QLatin1String("view_zoom_reset")) {
        m_zoomDelta = 0.0;
        emit fontChanged();
    } else if (id == QLatin1String("next_tab")) {
        if (m_workspace) {
            m_workspace->nextTab();
            requestFocusActiveTerminal();
        }
    } else if (id == QLatin1String("prev_tab")) {
        if (m_workspace) {
            m_workspace->prevTab();
            requestFocusActiveTerminal();
        }
    } else if (id.startsWith(QLatin1String("goto_tab_"))) {
        if (m_workspace) {
            if (id == QLatin1String("goto_tab_last")) {
                m_workspace->gotoLastTab();
            } else {
                bool ok = false;
                const int n = id.mid(9).toInt(&ok);
                if (ok && n >= 1) {
                    m_workspace->gotoTab(n);
                }
            }
            requestFocusActiveTerminal();
        }
    } else if (id == QLatin1String("open_kcommand_bar")) {
        setPaletteVisible(!m_paletteVisible);
    } else if (id == QLatin1String("toggle_sidebar")) {
        setSidebarVisible(!m_sidebarVisible);
    } else if (id == QLatin1String("new_split_right")) {
        if (wl) {
            const int curCol = wl->columnIndexOf(wl->activePaneId());
            wl->addColumnAfter(curCol >= 0 ? curCol : wl->columnCount() - 1);
            requestFocusActiveTerminal();
        }
    } else if (id == QLatin1String("new_split_down")) {
        if (wl) {
            wl->splitCurrentVertical();
            requestFocusActiveTerminal();
        }
    } else if (id == QLatin1String("toggle_split_zoom")) {
        if (wl) {
            wl->toggleSplitZoom();
            requestFocusActiveTerminal();
        }
    } else if (id == QLatin1String("equalize_splits")) {
        if (wl) {
            wl->equalizeSplits();
        }
    } else if (id == QLatin1String("focus_prev_column")) {
        if (wl) {
            wl->focusLeftColumn();
            requestFocusActiveTerminal();
        }
    } else if (id == QLatin1String("focus_next_column")) {
        if (wl) {
            wl->focusRightColumn();
            requestFocusActiveTerminal();
        }
    } else if (id == QLatin1String("focus_up")) {
        if (wl) {
            wl->focusUpSplit();
            requestFocusActiveTerminal();
        }
    } else if (id == QLatin1String("focus_down")) {
        if (wl) {
            wl->focusDownSplit();
            requestFocusActiveTerminal();
        }
    } else if (id == QLatin1String("options_show_menubar")) {
        m_config->setShowMenuBar(!m_config->showMenuBar());
        m_config->save();
        m_actions->setChecked(QStringLiteral("options_show_menubar"), m_config->showMenuBar());
        emit menuBarVisibleChanged();
    } else if (id == QLatin1String("options_configure")) {
        setPreferencesTab(0);
        setPreferencesVisible(true);
    } else if (id == QLatin1String("options_configure_keybinding")) {
        setPreferencesTab(2);
        setPreferencesVisible(true);
    }
}

void AppController::rebuildShortcuts() {
    for (QPointer<QShortcut>& sc : m_shortcuts) {
        if (sc) {
            delete sc.data();
        }
    }
    m_shortcuts.clear();
    m_shortcutsByAction.clear();

    if (!m_window || !m_actions) {
        emit shortcutsRebuilt();
        return;
    }

    QSet<QString> claimed;
    const QStringList ids = m_actions->allActionIds();
    for (const QString& id : ids) {
        const auto* entry = m_actions->action(id);
        if (!entry) {
            continue;
        }
        for (const QKeySequence& seq : entry->shortcuts) {
            if (seq.isEmpty()) {
                continue;
            }
            const QString key = seq.toString(QKeySequence::PortableText);
            if (claimed.contains(key)) {
                // Single-owner invariant: never register duplicate QShortcuts.
                continue;
            }
            claimed.insert(key);

            auto* sc = new QShortcut(seq, m_window.data());
            sc->setContext(Qt::WindowShortcut);
            sc->setEnabled(entry->enabled);
            QPointer<AppController> self = this;
            connect(sc, &QShortcut::activated, this, [self, id]() {
                if (self && self->m_actions) {
                    self->m_actions->triggerAction(id);
                }
            });
            m_shortcuts.append(sc);
            m_shortcutsByAction[id].append(sc);
        }
    }
    emit shortcutsRebuilt();
}

void AppController::syncShortcutStates() {
    if (!m_actions) {
        return;
    }
    for (auto it = m_shortcutsByAction.constBegin(); it != m_shortcutsByAction.constEnd(); ++it) {
        const bool enabled = m_actions->isEnabled(it.key());
        for (const QPointer<QShortcut>& sc : it.value()) {
            if (sc) {
                sc->setEnabled(enabled);
            }
        }
    }
}

void AppController::refreshTheme() {
    m_scheme = khostty::ColorScheme::resolve(*m_config);
    const QString customAccent = m_config->customAccentColor().trimmed();
    const QColor parsed(customAccent);
    if (!customAccent.isEmpty() && parsed.isValid()) {
        m_accentColor = parsed;
    } else if (QGuiApplication::instance()) {
        m_accentColor = QGuiApplication::palette().color(QPalette::Highlight);
    } else {
        m_accentColor = QColor(0x3d, 0xae, 0xe9);
    }
    applyThemeToAllSessions();
    emit themeChanged();
}

void AppController::applyThemeToSession(khostty::vt::TerminalSession* session) {
    if (!session) {
        return;
    }
    GhosttyColorRgb palette256[256];
    for (int i = 0; i < 256; ++i) {
        palette256[i] = toGhosttyRgb(m_scheme.color256(i));
    }
    session->setColorScheme(m_scheme.isDark());
    session->setDefaultColors(
        toGhosttyRgb(m_scheme.fg),
        toGhosttyRgb(m_scheme.bg),
        toGhosttyRgb(m_scheme.cursor),
        palette256);
}

void AppController::applyThemeToAllSessions() {
    if (!m_workspace) {
        return;
    }
    for (int t = 0; t < m_workspace->count(); ++t) {
        auto* wl = m_workspace->worklaneAt(t);
        if (!wl) {
            continue;
        }
        for (quint64 paneId : wl->allPaneIds()) {
            if (auto sess = wl->sessionForPane(paneId)) {
                applyThemeToSession(sess.get());
            }
        }
    }
}

void AppController::updateWindowTitle() {
    QString title;
    if (m_workspace) {
        if (auto* wl = m_workspace->currentWorklane()) {
            title = wl->displayTitle(QStringLiteral("Khostty"));
        }
    }
    if (title.isEmpty()) {
        title = QStringLiteral("Khostty");
    }
    if (m_windowTitle != title) {
        m_windowTitle = title;
        emit windowTitleChanged();
    }
}

void AppController::updateBlur() {
    if (m_blurHelper && m_config) {
        m_blurHelper->setBlurParameters(m_config->backgroundOpacity(), m_config->backgroundBlur());
    }
}

void AppController::updateSearchStateFromActive() {
    const auto sess = activeSession();
    if (!sess) {
        m_searchMatchCount = 0;
        m_searchSelectedIndex = -1;
        emit searchStateChanged();
        return;
    }
    m_searchMatchCount = static_cast<int>(sess->searchMatchCount());
    const auto sel = sess->searchSelectedIndex();
    m_searchSelectedIndex = sel.has_value() ? static_cast<int>(sel.value()) : -1;
    emit searchStateChanged();
}

void AppController::wireSessionSignals(const std::shared_ptr<khostty::vt::TerminalSession>& session) {
    if (!session) {
        return;
    }
    QPointer<AppController> self = this;
    std::weak_ptr<khostty::vt::TerminalSession> weakSess = session;

    connect(session.get(), &khostty::vt::TerminalSession::bell, this, [self, weakSess]() {
        if (!self) {
            return;
        }
        const auto s = weakSess.lock();
        const QString title = s && !s->title().isEmpty() ? s->title() : i18n("Khostty");
        self->emitNotification(QStringLiteral("bell"), title, i18n("Terminal bell"));
    });

    connect(session.get(), &khostty::vt::TerminalSession::desktopNotification,
            this, [self](const QString& title, const QString& body) {
                if (!self) {
                    return;
                }
                self->emitNotification(QStringLiteral("command_finished"),
                                       title.isEmpty() ? i18n("Khostty") : title,
                                       body);
            });

    connect(session.get(), &khostty::vt::TerminalSession::unsafePasteRequested,
            this, [self, weakSess](const QString& text, GhosttyClipboardLocation loc) {
                if (!self) {
                    return;
                }
                const QString preview = text.left(400);
                PendingConfirm req;
                req.kind = ConfirmKind::UnsafePaste;
                req.session = weakSess;
                req.title = i18n("Confirm Unsafe Paste");
                req.message = i18n("The pasted text contains control characters or newlines that may execute commands immediately.");
                req.detail = preview;
                req.acceptText = i18n("Paste Anyway");
                req.pasteText = text;
                req.clipboardLocation = static_cast<int>(loc);
                self->enqueueConfirm(std::move(req));
            });

    connect(session.get(), &khostty::vt::TerminalSession::clipboardWriteRequested,
            this, [self](GhosttyClipboardLocation loc, const QString& text, bool granted) {
                if (!self || !granted) {
                    return;
                }
                if (QClipboard* cb = QGuiApplication::clipboard()) {
                    const auto mode = (loc == GHOSTTY_CLIPBOARD_LOCATION_SELECTION)
                                          ? QClipboard::Selection
                                          : QClipboard::Clipboard;
                    cb->setText(text, mode);
                }
            });

    connect(session.get(), &khostty::vt::TerminalSession::clipboardReadRequested,
            this, [self, weakSess](quint64 requestId,
                                   GhosttyClipboardLocation loc,
                                   const QStringList&,
                                   const QString& programName) {
                if (!self) {
                    return;
                }
                const auto s = weakSess.lock();
                if (!s) {
                    return;
                }
                if (self->m_config->allowOsc52Read()) {
                    QString text;
                    if (QClipboard* cb = QGuiApplication::clipboard()) {
                        const auto mode = (loc == GHOSTTY_CLIPBOARD_LOCATION_SELECTION)
                                              ? QClipboard::Selection
                                              : QClipboard::Clipboard;
                        text = cb->text(mode);
                    }
                    s->completeClipboardRead(requestId, text);
                    return;
                }
                PendingConfirm req;
                req.kind = ConfirmKind::ClipboardRead;
                req.session = weakSess;
                req.title = i18n("Clipboard Read Request");
                req.message = programName.isEmpty()
                                  ? i18n("A terminal application requested to read your clipboard (OSC 52).")
                                  : i18n("%1 requested to read your clipboard (OSC 52).", programName);
                req.detail = i18n("Deny if you did not expect this program to access clipboard contents.");
                req.acceptText = i18n("Allow Once");
                req.requestId = requestId;
                req.clipboardLocation = static_cast<int>(loc);
                self->enqueueConfirm(std::move(req));
            });

    connect(session.get(), &khostty::vt::TerminalSession::searchChanged, this, [self, weakSess]() {
        if (!self) {
            return;
        }
        if (weakSess.lock() == self->activeSession()) {
            self->updateSearchStateFromActive();
        }
    });
}

void AppController::enqueueConfirm(PendingConfirm item) {
    m_pendingConfirms.enqueue(std::move(item));
    emit confirmDialogChanged();
}

std::shared_ptr<khostty::vt::TerminalSession> AppController::activeSession() const {
    if (!m_workspace) {
        return nullptr;
    }
    auto* wl = m_workspace->currentWorklane();
    if (!wl) {
        return nullptr;
    }
    return wl->sessionForPane(wl->activePaneId());
}

std::shared_ptr<khostty::vt::TerminalSession> AppController::sessionByPane(quint64 paneId) const {
    if (!m_workspace || paneId == 0) {
        return nullptr;
    }
    const int tabIdx = m_workspace->tabIndexForPane(paneId);
    auto* wl = m_workspace->worklaneAt(tabIdx);
    return wl ? wl->sessionForPane(paneId) : nullptr;
}

void AppController::emitNotification(const QString& eventId, const QString& title, const QString& body) {
    auto* notification = new KNotification(eventId, KNotification::CloseOnTimeout);
    notification->setComponentName(QStringLiteral("com.github.khostty"));
    notification->setTitle(title);
    notification->setText(body);
    notification->sendEvent();
}

} // namespace khostty::qml
