#pragma once

#include "render/terminal_item.h"

#include <QPointer>
#include <QString>

namespace khostty {
class ActionRegistry;
}

namespace khostty::model {
class WorklaneModel;
}

namespace khostty::qml {

/**
 * Thin QML-facing wrapper around khostty::render::TerminalItem that binds a
 * session from WorklaneModel by (worklaneModel, paneId) and injects the
 * single-owner ActionRegistry shortcut predicate.
 *
 * Ownership invariant: NEVER creates or destroys PTYs or TerminalSessions.
 */
class TerminalPaneItem : public khostty::render::TerminalItem {
    Q_OBJECT

    Q_PROPERTY(QObject* worklaneModel READ worklaneModel WRITE setWorklaneModel NOTIFY worklaneModelChanged)
    Q_PROPERTY(quint64 paneId READ paneId WRITE setPaneId NOTIFY paneIdChanged)
    Q_PROPERTY(QObject* actionRegistry READ actionRegistry WRITE setActionRegistry NOTIFY actionRegistryChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionStateChanged)

public:
    explicit TerminalPaneItem(QQuickItem* parent = nullptr);
    ~TerminalPaneItem() override = default;

    [[nodiscard]] QObject* worklaneModel() const;
    void setWorklaneModel(QObject* model);

    [[nodiscard]] quint64 paneId() const { return m_paneId; }
    void setPaneId(quint64 paneId);

    [[nodiscard]] QObject* actionRegistry() const;
    void setActionRegistry(QObject* registry);

    [[nodiscard]] bool hasSelection() const;

    Q_INVOKABLE QString urlAt(double logicalX, double logicalY) const;
    Q_INVOKABLE QString selectedText() const;
    Q_INVOKABLE QString workingDirectory() const;
    Q_INVOKABLE void forceTerminalFocus();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void selectAll();

signals:
    void worklaneModelChanged();
    void paneIdChanged();
    void actionRegistryChanged();
    void selectionStateChanged();

private:
    void rebindSession();
    void updateShortcutPredicate();

    QPointer<khostty::model::WorklaneModel> m_worklane;
    QPointer<khostty::ActionRegistry> m_actions;
    QMetaObject::Connection m_layoutConn;
    quint64 m_paneId = 0;
};

} // namespace khostty::qml
