#include "qml/terminal_pane_item.h"

#include "config/action_registry.h"
#include "model/worklane_model.h"

#include <QQuickWindow>

namespace khostty::qml {

TerminalPaneItem::TerminalPaneItem(QQuickItem* parent)
    : khostty::render::TerminalItem(parent) {}

QObject* TerminalPaneItem::worklaneModel() const {
    return m_worklane.data();
}

void TerminalPaneItem::setWorklaneModel(QObject* model) {
    auto* wl = qobject_cast<khostty::model::WorklaneModel*>(model);
    if (m_worklane == wl) {
        return;
    }
    if (m_layoutConn) {
        disconnect(m_layoutConn);
        m_layoutConn = {};
    }
    m_worklane = wl;
    if (m_worklane) {
        m_layoutConn = connect(m_worklane, &khostty::model::WorklaneModel::layoutChanged,
                               this, &TerminalPaneItem::rebindSession);
    }
    emit worklaneModelChanged();
    rebindSession();
}

void TerminalPaneItem::setPaneId(quint64 paneId) {
    if (m_paneId == paneId) {
        return;
    }
    m_paneId = paneId;
    emit paneIdChanged();
    rebindSession();
}

QObject* TerminalPaneItem::actionRegistry() const {
    return m_actions.data();
}

void TerminalPaneItem::setActionRegistry(QObject* registry) {
    auto* ar = qobject_cast<khostty::ActionRegistry*>(registry);
    if (m_actions == ar) {
        return;
    }
    m_actions = ar;
    updateShortcutPredicate();
    emit actionRegistryChanged();
}

bool TerminalPaneItem::hasSelection() const {
    const auto sess = session();
    return sess && sess->hasSelection();
}

QString TerminalPaneItem::urlAt(double logicalX, double logicalY) const {
    const auto sess = session();
    if (!sess) {
        return {};
    }
    const double dpr = window() ? window()->devicePixelRatio() : 1.0;
    return sess->urlAtPixel(logicalX * dpr, logicalY * dpr);
}

QString TerminalPaneItem::selectedText() const {
    const auto sess = session();
    return sess ? sess->selectedText() : QString();
}

QString TerminalPaneItem::workingDirectory() const {
    const auto sess = session();
    return sess ? sess->currentWorkingDirectory() : QString();
}

void TerminalPaneItem::forceTerminalFocus() {
    forceActiveFocus(Qt::OtherFocusReason);
}

void TerminalPaneItem::clearSelection() {
    if (const auto sess = session()) {
        sess->clearSelection();
    }
}

void TerminalPaneItem::selectAll() {
    if (const auto sess = session()) {
        sess->selectAll();
    }
}

void TerminalPaneItem::rebindSession() {
    if (!m_worklane || m_paneId == 0) {
        setSession({});
        return;
    }
    setSession(m_worklane->sessionForPane(m_paneId));
}

void TerminalPaneItem::updateShortcutPredicate() {
    if (!m_actions) {
        setShortcutPredicate({});
        return;
    }
    QPointer<khostty::ActionRegistry> guard = m_actions;
    setShortcutPredicate([guard](int key, Qt::KeyboardModifiers mods) -> bool {
        if (!guard) {
            return false;
        }
        return !guard->matchesKeyEvent(key, mods).isEmpty();
    });
}

} // namespace khostty::qml
