#include "model/sidebar_model.h"
#include "model/worklane_model.h"
#include "model/workspace_model.h"

#include <QDir>

namespace khostty::model {

SidebarModel::SidebarModel(WorkspaceModel *workspace, QObject *parent)
    : QAbstractListModel(parent), m_workspace(workspace) {
  if (m_workspace) {
    connect(m_workspace, &WorkspaceModel::workspaceChanged, this,
            &SidebarModel::scheduleRebuild);
  }
  rebuild();
}

int SidebarModel::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant SidebarModel::data(const QModelIndex &index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) {
    return {};
  }
  const Row &r = m_rows[index.row()];
  switch (role) {
  case Qt::DisplayRole:
  case TitleRole:
    return r.title;
  case ItemTypeRole:
    return static_cast<int>(r.type);
  case TabIndexRole:
    return r.tabIndex;
  case PaneIdRole:
    return r.paneId;
  case PaneCountRole:
    return r.paneCount;
  case IsCurrentTabRole:
    return r.isCurrentTab;
  case PwdRole:
    return r.pwd;
  case ColTagRole:
    return r.colTag;
  case IsActiveRole:
    return r.isActive;
  case HasAlertRole:
    return r.hasAlert;
  default:
    return {};
  }
}

QHash<int, QByteArray> SidebarModel::roleNames() const {
  return {
      {ItemTypeRole, QByteArrayLiteral("itemType")},
      {TitleRole, QByteArrayLiteral("title")},
      {TabIndexRole, QByteArrayLiteral("tabIndex")},
      {PaneIdRole, QByteArrayLiteral("paneId")},
      {PaneCountRole, QByteArrayLiteral("paneCount")},
      {IsCurrentTabRole, QByteArrayLiteral("isCurrentTab")},
      {PwdRole, QByteArrayLiteral("pwd")},
      {ColTagRole, QByteArrayLiteral("colTag")},
      {IsActiveRole, QByteArrayLiteral("isActive")},
      {HasAlertRole, QByteArrayLiteral("hasAlert")},
  };
}

QString SidebarModel::formatPwd(const QString &fullPath) {
  if (fullPath.isEmpty()) {
    return QStringLiteral("~");
  }
  const QString home = QDir::homePath();
  if (fullPath == home) {
    return QStringLiteral("~");
  }
  if (fullPath.startsWith(home + QLatin1Char('/'))) {
    return QStringLiteral("~") + fullPath.mid(home.length());
  }
  return fullPath;
}

QString SidebarModel::resolveSemanticTitle(const QString &processName,
                                           const QString &rawTitle,
                                           const QString &fallback) {
  const QString title = rawTitle.trimmed();
  if (!processName.isEmpty() &&
      (title.isEmpty() || title == QStringLiteral("~") ||
       title == QStringLiteral("Terminal"))) {
    return processName;
  }
  return title.isEmpty() ? fallback : title;
}

void SidebarModel::setActive(bool active) {
  if (m_active == active) {
    return;
  }
  m_active = active;
  emit activeChanged(m_active);
  if (m_active && m_dirty) {
    rebuild();
  }
}

void SidebarModel::scheduleRebuild() {
  if (!m_active) {
    m_dirty = true;
    return;
  }
  rebuild();
}

void SidebarModel::rebuild() {
  m_dirty = false;
  beginResetModel();
  m_rows.clear();
  m_tabRowCount = 0;
  m_laneRowCount = 0;

  if (m_workspace) {
    const int tabCount = m_workspace->count();
    const quint64 globalActivePane = m_workspace->activePaneId();

    for (int t = 0; t < tabCount; ++t) {
      WorklaneModel *wl = m_workspace->worklaneAt(t);
      if (!wl) {
        continue;
      }

      Row tabRow;
      tabRow.type = TypeTab;
      tabRow.tabIndex = t;
      tabRow.paneId = 0;
      tabRow.paneCount = wl->paneCount();
      tabRow.isCurrentTab = (t == m_workspace->currentIndex());
      const quint64 activeInTab = wl->activePaneId();
      tabRow.title = resolveSemanticTitle(
          wl->paneProcessName(activeInTab), wl->activeTitle(),
          QStringLiteral("Tab %1").arg(t + 1));
      tabRow.hasAlert = wl->hasAnyAlert();
      m_rows.append(std::move(tabRow));
      ++m_tabRowCount;

      const int colCount = wl->columnCount();
      for (int c = 0; c < colCount; ++c) {
        const int rCount = wl->rowCountInColumn(c);
        for (int r = 0; r < rCount; ++r) {
          const quint64 paneId = wl->paneIdAt(c, r);
          if (paneId == 0) {
            continue;
          }
          Row laneRow;
          laneRow.type = TypeLane;
          laneRow.tabIndex = t;
          laneRow.paneId = paneId;
          laneRow.paneCount = wl->paneCount();
          laneRow.isCurrentTab = (t == m_workspace->currentIndex());
          laneRow.title = resolveSemanticTitle(
              wl->paneProcessName(paneId), wl->paneTitle(paneId),
              QStringLiteral("Terminal"));
          laneRow.pwd = formatPwd(wl->panePwd(paneId));
          laneRow.colTag =
              WorklaneModel::formatPositionTag(c, colCount, r, rCount);
          laneRow.isActive = (paneId == globalActivePane);
          laneRow.hasAlert = wl->paneHasAlert(paneId);
          m_rows.append(std::move(laneRow));
          ++m_laneRowCount;
        }
      }
    }
  }

  endResetModel();
  emit rebuilt();
}

void SidebarModel::activateRow(int row) {
  if (!m_workspace || row < 0 || row >= m_rows.size()) {
    return;
  }
  const Row &r = m_rows[row];
  m_workspace->setCurrentIndex(r.tabIndex);
  if (r.type == TypeLane && r.paneId != 0) {
    if (WorklaneModel *wl = m_workspace->worklaneAt(r.tabIndex)) {
      wl->setActivePane(r.paneId);
      wl->clearPaneAlert(r.paneId);
    }
  }
}

bool SidebarModel::moveTab(int fromTabIndex, int toTabIndex) {
  return m_workspace ? m_workspace->moveTab(fromTabIndex, toTabIndex) : false;
}

bool SidebarModel::movePane(quint64 paneId, int targetTabIndex,
                            quint64 targetPaneId, bool insertAfter,
                            bool stackUnder) {
  return m_workspace ? m_workspace->movePane(paneId, targetTabIndex,
                                             targetPaneId, insertAfter,
                                             stackUnder)
                     : false;
}

bool SidebarModel::canDropPaneOnRow(quint64 draggedPaneId,
                                    int targetRow) const {
  if (!m_workspace || targetRow < 0 || targetRow >= m_rows.size()) {
    return false;
  }
  return m_workspace->canMovePane(draggedPaneId, m_rows[targetRow].tabIndex);
}

} // namespace khostty::model
