#include "model/workspace_model.h"
#include "config/khostty_config.h"

#include <QDir>
#include <algorithm>

namespace khostty::model {

WorkspaceModel::WorkspaceModel(QObject *parent, SessionFactory factory)
    : QAbstractListModel(parent), m_sessionFactory(std::move(factory)) {}

int WorkspaceModel::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : static_cast<int>(m_tabs.size());
}

QVariant WorkspaceModel::data(const QModelIndex &index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= m_tabs.size()) {
    return {};
  }
  const int idx = index.row();
  const TabEntry &tab = m_tabs[idx];
  WorklaneModel *wl = tab.worklane;
  switch (role) {
  case Qt::DisplayRole:
  case DisplayTitleRole:
    return tabDisplayTitle(idx);
  case TabIndexRole:
    return idx;
  case TitleRole: {
    const QString base = wl ? wl->activeTitle() : QString();
    if (!base.isEmpty()) {
      return base;
    }
    return tab.customTitle.isEmpty() ? QStringLiteral("Terminal")
                                     : tab.customTitle;
  }
  case PaneCountRole:
    return wl ? wl->paneCount() : 0;
  case ColumnCountRole:
    return wl ? wl->columnCount() : 0;
  case IsCurrentRole:
    return idx == m_currentIndex;
  case HasAlertRole:
    return wl ? wl->hasAnyAlert() : false;
  case SessionDomainRole:
    return wl ? wl->sessionDomain() : QString();
  case WorklaneRole:
    return QVariant::fromValue(static_cast<QObject *>(wl));
  default:
    return {};
  }
}

QHash<int, QByteArray> WorkspaceModel::roleNames() const {
  return {
      {TabIndexRole, QByteArrayLiteral("tabIndex")},
      {TitleRole, QByteArrayLiteral("title")},
      {DisplayTitleRole, QByteArrayLiteral("displayTitle")},
      {PaneCountRole, QByteArrayLiteral("paneCount")},
      {ColumnCountRole, QByteArrayLiteral("columnCount")},
      {IsCurrentRole, QByteArrayLiteral("isCurrent")},
      {HasAlertRole, QByteArrayLiteral("hasAlert")},
      {SessionDomainRole, QByteArrayLiteral("sessionDomain")},
      {WorklaneRole, QByteArrayLiteral("worklane")},
  };
}

void WorkspaceModel::setSessionFactory(SessionFactory factory) {
  m_sessionFactory = std::move(factory);
  for (TabEntry &tab : m_tabs) {
    if (tab.worklane) {
      tab.worklane->setSessionFactory(m_sessionFactory);
    }
  }
}

void WorkspaceModel::setConfig(KhosttyConfig *config) {
  m_config = config;
  for (TabEntry &tab : m_tabs) {
    if (tab.worklane) {
      tab.worklane->setConfig(config);
    }
  }
}

WorklaneModel *WorkspaceModel::currentWorklane() const {
  return worklaneAt(m_currentIndex);
}

WorklaneModel *WorkspaceModel::worklaneAt(int index) const {
  if (index < 0 || index >= m_tabs.size()) {
    return nullptr;
  }
  return m_tabs[index].worklane;
}

quint64 WorkspaceModel::activePaneId() const {
  WorklaneModel *wl = currentWorklane();
  return wl ? wl->activePaneId() : 0;
}

QString WorkspaceModel::tabDisplayTitle(int index) const {
  if (index < 0 || index >= m_tabs.size()) {
    return {};
  }
  const TabEntry &tab = m_tabs[index];
  if (!tab.worklane) {
    return tab.customTitle.isEmpty() ? QStringLiteral("Terminal")
                                     : tab.customTitle;
  }
  const QString fallback = tab.customTitle.isEmpty()
                               ? QStringLiteral("Terminal")
                               : tab.customTitle;
  return tab.worklane->displayTitle(fallback);
}

int WorkspaceModel::tabIndexForPane(quint64 paneId) const {
  for (int i = 0; i < m_tabs.size(); ++i) {
    if (m_tabs[i].worklane && m_tabs[i].worklane->containsPane(paneId)) {
      return i;
    }
  }
  return -1;
}

bool WorkspaceModel::canMovePane(quint64 paneId, int targetTabIndex) const {
  const int srcTabIdx = tabIndexForPane(paneId);
  WorklaneModel *srcWl = worklaneAt(srcTabIdx);
  WorklaneModel *tgtWl = worklaneAt(targetTabIndex);
  return srcWl && tgtWl && tgtWl->canAcceptPaneFrom(srcWl);
}

void WorkspaceModel::emitTabChanged(int index) {
  if (index >= 0 && index < m_tabs.size()) {
    const QModelIndex mi = this->index(index, 0);
    emit dataChanged(mi, mi);
  }
}

void WorkspaceModel::notifyMultiTabIfChanged(bool wasMulti) {
  const bool nowMulti = multiTabEnabled();
  if (nowMulti != wasMulti) {
    m_wasMultiTab = nowMulti;
    emit multiTabEnabledChanged(nowMulti);
  }
}

void WorkspaceModel::wireWorklane(WorklaneModel *wl) {
  auto indexForWl = [this, wl]() -> int {
    for (int i = 0; i < m_tabs.size(); ++i) {
      if (m_tabs[i].worklane == wl) {
        return i;
      }
    }
    return -1;
  };

  connect(wl, &WorklaneModel::titleChanged, this,
          [this, wl, indexForWl](const QString &t) {
            const int idx = indexForWl();
            if (idx >= 0) {
              emitTabChanged(idx);
              if (idx == m_currentIndex) {
                emit titleChanged(t);
              }
              emit workspaceChanged();
            }
          });
  connect(wl, &WorklaneModel::layoutChanged, this, [this, indexForWl]() {
    const int idx = indexForWl();
    if (idx >= 0) {
      emitTabChanged(idx);
      emit workspaceChanged();
    }
  });
  connect(wl, &WorklaneModel::alertsChanged, this, [this, indexForWl]() {
    const int idx = indexForWl();
    if (idx >= 0) {
      emitTabChanged(idx);
      emit workspaceChanged();
    }
  });
  connect(wl, &WorklaneModel::paneMetadataChanged, this,
          [this, indexForWl](quint64) {
            const int idx = indexForWl();
            if (idx >= 0) {
              emitTabChanged(idx);
              emit workspaceChanged();
            }
          });
  connect(wl, &WorklaneModel::activePaneChanged, this,
          [this, indexForWl](quint64 paneId) {
            const int idx = indexForWl();
            if (idx == m_currentIndex) {
              emit activePaneChanged(paneId);
            }
            emit workspaceChanged();
          });
  connect(wl, &WorklaneModel::empty, this, [this, indexForWl]() {
    const int idx = indexForWl();
    if (idx >= 0) {
      closeTab(idx);
    }
  });
}

WorklaneModel *WorkspaceModel::createTab(const QString &title,
                                         const QString &initialDir,
                                         const QString &sessionDomain) {
  return createTab(title, initialDir, sessionDomain, nullptr);
}

WorklaneModel *WorkspaceModel::createTab(
    const QString &title, const QString &initialDir,
    const QString &sessionDomain,
    std::shared_ptr<TerminalSession> initialSession) {
  const bool wasMulti = multiTabEnabled();
  const QString dir =
      initialDir.trimmed().isEmpty() ? QDir::homePath() : initialDir.trimmed();

  auto *wl = new WorklaneModel(this, dir, m_sessionFactory, true,
                               std::move(initialSession));
  wl->setConfig(m_config);
  wl->setSessionDomain(sessionDomain);
  wireWorklane(wl);

  const int idx = static_cast<int>(m_tabs.size());
  beginInsertRows(QModelIndex(), idx, idx);
  m_tabs.append({wl, title.trimmed()});
  endInsertRows();

  emit countChanged(count());
  notifyMultiTabIfChanged(wasMulti);
  setCurrentIndex(idx);
  emit workspaceChanged();
  return wl;
}

WorklaneModel *WorkspaceModel::newTab() {
  QString dir;
  if (m_config && m_config->newTabInheritsPwd()) {
    if (WorklaneModel *cur = currentWorklane()) {
      dir = cur->panePwd(cur->activePaneId());
    }
  }
  return createTab(QString(), dir);
}

bool WorkspaceModel::closeTab(int index) {
  if (index < 0 || index >= m_tabs.size()) {
    return false;
  }
  const bool wasMulti = multiTabEnabled();
  WorklaneModel *wl = m_tabs[index].worklane;

  beginRemoveRows(QModelIndex(), index, index);
  m_tabs.removeAt(index);
  endRemoveRows();

  if (wl) {
    wl->disconnect(this);
    wl->deleteLater();
  }

  emit countChanged(count());
  notifyMultiTabIfChanged(wasMulti);

  if (m_tabs.isEmpty()) {
    m_currentIndex = -1;
    emit currentIndexChanged(-1);
    emit activePaneChanged(0);
    emit titleChanged(QString());
    emit workspaceChanged();
    emit empty();
    return true;
  }

  const int newIdx = std::clamp(m_currentIndex, 0, count() - 1);
  if (newIdx != m_currentIndex) {
    m_currentIndex = newIdx;
    emit currentIndexChanged(m_currentIndex);
  }
  emitTabChanged(m_currentIndex);
  emit activePaneChanged(activePaneId());
  if (WorklaneModel *cur = currentWorklane()) {
    emit titleChanged(cur->activeTitle());
  }
  emit workspaceChanged();
  return true;
}

bool WorkspaceModel::closeCurrentTab() { return closeTab(m_currentIndex); }

void WorkspaceModel::setCurrentIndex(int index) {
  if (m_tabs.isEmpty()) {
    return;
  }
  const int clamped = std::clamp(index, 0, count() - 1);
  if (m_currentIndex == clamped) {
    return;
  }
  const int oldIdx = m_currentIndex;
  m_currentIndex = clamped;
  if (oldIdx >= 0 && oldIdx < count()) {
    emitTabChanged(oldIdx);
  }
  emitTabChanged(m_currentIndex);
  emit currentIndexChanged(m_currentIndex);

  if (WorklaneModel *wl = currentWorklane()) {
    if (wl->activePaneId() != 0) {
      wl->clearPaneAlert(wl->activePaneId());
    }
    emit activePaneChanged(wl->activePaneId());
    emit titleChanged(wl->activeTitle());
  }
  emit workspaceChanged();
}

void WorkspaceModel::nextTab() {
  if (count() > 1) {
    setCurrentIndex((m_currentIndex + 1) % count());
  }
}

void WorkspaceModel::prevTab() {
  if (count() > 1) {
    setCurrentIndex((m_currentIndex - 1 + count()) % count());
  }
}

void WorkspaceModel::gotoTab(int oneBasedIndex) {
  if (count() == 0 || oneBasedIndex < 1) {
    return;
  }
  setCurrentIndex(std::min(oneBasedIndex, count()) - 1);
}

void WorkspaceModel::gotoLastTab() {
  if (count() > 0) {
    setCurrentIndex(count() - 1);
  }
}

bool WorkspaceModel::moveTab(int fromIndex, int toIndex) {
  if (fromIndex == toIndex || fromIndex < 0 || toIndex < 0 ||
      fromIndex >= count() || toIndex >= count()) {
    return false;
  }
  const int destForQt = (toIndex > fromIndex) ? (toIndex + 1) : toIndex;
  beginMoveRows(QModelIndex(), fromIndex, fromIndex, QModelIndex(), destForQt);
  m_tabs.move(fromIndex, toIndex);
  endMoveRows();

  if (m_currentIndex == fromIndex) {
    m_currentIndex = toIndex;
    emit currentIndexChanged(m_currentIndex);
  } else if (fromIndex < m_currentIndex && toIndex >= m_currentIndex) {
    --m_currentIndex;
    emit currentIndexChanged(m_currentIndex);
  } else if (fromIndex > m_currentIndex && toIndex <= m_currentIndex) {
    ++m_currentIndex;
    emit currentIndexChanged(m_currentIndex);
  }

  emit dataChanged(index(0, 0), index(count() - 1, 0));
  emit workspaceChanged();
  return true;
}

bool WorkspaceModel::movePane(quint64 paneId, int targetTabIndex,
                              quint64 targetPaneId, bool insertAfter,
                              bool stackUnder) {
  const int sourceTabIndex = tabIndexForPane(paneId);
  WorklaneModel *sourceWl = worklaneAt(sourceTabIndex);
  WorklaneModel *targetWl = worklaneAt(targetTabIndex);
  if (!sourceWl || !targetWl) {
    return false;
  }
  if (!targetWl->canAcceptPaneFrom(sourceWl)) {
    return false;
  }

  // Guard no-op moves within the same tab (exact parity with MainWindow::movePane).
  if (sourceWl == targetWl) {
    if (sourceWl->paneCount() <= 1 || targetPaneId == paneId) {
      return false;
    }
    const int srcCol = sourceWl->columnIndexOf(paneId);
    const int srcRow = sourceWl->rowIndexOf(paneId);
    if (targetPaneId != 0) {
      const int tgtCol = targetWl->columnIndexOf(targetPaneId);
      const int tgtRow = targetWl->rowIndexOf(targetPaneId);
      if (!stackUnder) {
        if (sourceWl->rowCountInColumn(srcCol) == 1 && srcCol == tgtCol) {
          return false;
        }
        if (srcCol == tgtCol - 1 && !insertAfter) {
          return false;
        }
        if (srcCol == tgtCol + 1 && insertAfter) {
          return false;
        }
      } else {
        if (srcCol == tgtCol && srcRow == tgtRow + 1) {
          return false;
        }
      }
    }
  }

  DetachedPane detached = sourceWl->detachPane(paneId);
  if (!detached.isValid()) {
    return false;
  }

  if (stackUnder) {
    if (targetPaneId != 0) {
      const int destCol = targetWl->columnIndexOf(targetPaneId);
      const int destRow = targetWl->rowIndexOf(targetPaneId);
      if (destCol != -1 && destRow != -1) {
        targetWl->attachPaneToColumn(std::move(detached), destCol, destRow + 1);
      } else {
        const int lastCol = std::max(0, targetWl->columnCount() - 1);
        targetWl->attachPaneToColumn(std::move(detached), lastCol,
                                     targetWl->rowCountInColumn(lastCol));
      }
    } else {
      const int lastCol = std::max(0, targetWl->columnCount() - 1);
      targetWl->attachPaneToColumn(std::move(detached), lastCol,
                                   targetWl->rowCountInColumn(lastCol));
    }
  } else {
    if (targetPaneId != 0) {
      const int destCol = targetWl->columnIndexOf(targetPaneId);
      const int insertCol =
          (destCol != -1) ? (insertAfter ? destCol + 1 : destCol)
                          : targetWl->columnCount();
      targetWl->attachPaneAsColumn(std::move(detached), insertCol);
    } else {
      targetWl->attachPaneAsColumn(std::move(detached), targetWl->columnCount());
    }
  }

  setCurrentIndex(targetTabIndex);
  emitTabChanged(targetTabIndex);
  if (sourceTabIndex != targetTabIndex && sourceTabIndex >= 0 &&
      sourceTabIndex < count()) {
    emitTabChanged(sourceTabIndex);
  }
  emit workspaceChanged();
  return true;
}

} // namespace khostty::model
