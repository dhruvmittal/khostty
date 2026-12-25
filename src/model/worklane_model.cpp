#include "model/worklane_model.h"
#include "config/khostty_config.h"

#include <QDir>
#include <QTimer>
#include <algorithm>
#include <atomic>
#include <cmath>

namespace khostty::model {

namespace {
std::atomic<quint64> g_nextId{1};
constexpr double kMinSplitHeightRatio = 0.05;
} // namespace

quint64 WorklaneModel::nextGlobalId() {
  return g_nextId.fetch_add(1, std::memory_order_relaxed);
}

WorklaneModel::WorklaneModel(QObject *parent, const QString &initialDir,
                             SessionFactory factory, bool createInitialColumn,
                             std::shared_ptr<TerminalSession> initialSession)
    : QAbstractListModel(parent), m_sessionFactory(std::move(factory)) {
  if (createInitialColumn) {
    addColumn(initialDir, std::move(initialSession));
  }
}

WorklaneModel::~WorklaneModel() {
  for (ColumnEntry &col : m_columns) {
    for (PaneEntry &pane : col.panes) {
      unwireSession(pane);
    }
  }
}

int WorklaneModel::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : static_cast<int>(m_columns.size());
}

QVariant WorklaneModel::data(const QModelIndex &index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= m_columns.size()) {
    return {};
  }
  const int colIdx = index.row();
  const ColumnEntry &col = m_columns[colIdx];
  switch (role) {
  case ColumnIdRole:
    return col.id;
  case WidthRatioRole:
    return col.widthRatio;
  case ComputedWidthRole:
    return col.computedWidth;
  case ComputedXRole:
    return col.computedX;
  case SeparatorXRole:
    return separatorX(colIdx);
  case RowCountRole:
    return static_cast<int>(col.panes.size());
  case PanesRole:
    return buildPanesVariantList(colIdx);
  default:
    return {};
  }
}

QHash<int, QByteArray> WorklaneModel::roleNames() const {
  return {
      {ColumnIdRole, QByteArrayLiteral("columnId")},
      {WidthRatioRole, QByteArrayLiteral("widthRatio")},
      {ComputedWidthRole, QByteArrayLiteral("computedWidth")},
      {ComputedXRole, QByteArrayLiteral("computedX")},
      {SeparatorXRole, QByteArrayLiteral("separatorX")},
      {RowCountRole, QByteArrayLiteral("rowCount")},
      {PanesRole, QByteArrayLiteral("panes")},
  };
}

void WorklaneModel::setSessionFactory(SessionFactory factory) {
  m_sessionFactory = std::move(factory);
}

void WorklaneModel::setConfig(KhosttyConfig *config) { m_config = config; }

void WorklaneModel::setSessionDomain(const QString &domain) {
  const QString norm =
      domain.trimmed().isEmpty() ? QStringLiteral("local") : domain.trimmed();
  if (m_sessionDomain == norm) {
    return;
  }
  m_sessionDomain = norm;
  emit sessionDomainChanged(m_sessionDomain);
}

bool WorklaneModel::canAcceptPaneFrom(const WorklaneModel *source) const {
  return source != nullptr && source->m_sessionDomain == m_sessionDomain;
}

int WorklaneModel::columnCount() const {
  return static_cast<int>(m_columns.size());
}

int WorklaneModel::rowCountInColumn(int colIdx) const {
  if (colIdx < 0 || colIdx >= m_columns.size()) {
    return 0;
  }
  return static_cast<int>(m_columns[colIdx].panes.size());
}

int WorklaneModel::paneCount() const {
  int total = 0;
  for (const ColumnEntry &col : m_columns) {
    total += static_cast<int>(col.panes.size());
  }
  return total;
}

QString WorklaneModel::displayTitle(const QString &fallback) const {
  const QString base = m_activeTitle.isEmpty() ? fallback : m_activeTitle;
  const int count = paneCount();
  if (count > 1) {
    return QStringLiteral("%1 · %2").arg(base).arg(count);
  }
  return base;
}

bool WorklaneModel::hasAnySplit() const {
  if (m_columns.size() > 1) {
    return true;
  }
  return m_columns.size() == 1 && m_columns[0].panes.size() > 1;
}

bool WorklaneModel::hasAnyAlert() const {
  for (const ColumnEntry &col : m_columns) {
    for (const PaneEntry &pane : col.panes) {
      if (pane.hasAlert) {
        return true;
      }
    }
  }
  return false;
}

bool WorklaneModel::showHeader(bool showHeaderOnlyOnSplit) const {
  return !showHeaderOnlyOnSplit || hasAnySplit();
}

bool WorklaneModel::showWorklaneScrollbar(bool prefEnabled) const {
  return prefEnabled && m_columns.size() > 1;
}

quint64 WorklaneModel::paneIdAt(int colIdx, int rowIdx) const {
  if (colIdx < 0 || colIdx >= m_columns.size()) {
    return 0;
  }
  const ColumnEntry &col = m_columns[colIdx];
  if (rowIdx < 0 || rowIdx >= col.panes.size()) {
    return 0;
  }
  return col.panes[rowIdx].id;
}

QList<quint64> WorklaneModel::allPaneIds() const {
  QList<quint64> ids;
  for (const ColumnEntry &col : m_columns) {
    for (const PaneEntry &pane : col.panes) {
      ids.append(pane.id);
    }
  }
  return ids;
}

WorklaneModel::PaneLocation WorklaneModel::locatePane(quint64 paneId) const {
  if (paneId == 0) {
    return {};
  }
  for (int c = 0; c < m_columns.size(); ++c) {
    const auto &panes = m_columns[c].panes;
    for (int r = 0; r < panes.size(); ++r) {
      if (panes[r].id == paneId) {
        return {c, r};
      }
    }
  }
  return {};
}

WorklaneModel::PaneEntry *WorklaneModel::findPaneEntry(quint64 paneId) {
  const PaneLocation loc = locatePane(paneId);
  return loc.isValid() ? &m_columns[loc.colIdx].panes[loc.rowIdx] : nullptr;
}

const WorklaneModel::PaneEntry *
WorklaneModel::findPaneEntry(quint64 paneId) const {
  const PaneLocation loc = locatePane(paneId);
  return loc.isValid() ? &m_columns[loc.colIdx].panes[loc.rowIdx] : nullptr;
}

int WorklaneModel::columnIndexOf(quint64 paneId) const {
  return locatePane(paneId).colIdx;
}

int WorklaneModel::rowIndexOf(quint64 paneId) const {
  return locatePane(paneId).rowIdx;
}

bool WorklaneModel::containsPane(quint64 paneId) const {
  return locatePane(paneId).isValid();
}

std::shared_ptr<TerminalSession>
WorklaneModel::sessionForPane(quint64 paneId) const {
  const PaneEntry *entry = findPaneEntry(paneId);
  return entry ? entry->session : nullptr;
}

QObject *WorklaneModel::sessionObject(quint64 paneId) const {
  const PaneEntry *entry = findPaneEntry(paneId);
  return (entry && entry->session) ? entry->session.get() : nullptr;
}

QVariantMap WorklaneModel::buildPaneVariantMap(int colIdx, int rowIdx) const {
  const PaneEntry &pane = m_columns[colIdx].panes[rowIdx];
  const bool split = hasAnySplit();
  const bool showHdr =
      showHeader(m_config ? m_config->showHeaderOnlyOnSplit() : true);
  return {
      {QStringLiteral("paneId"), pane.id},
      {QStringLiteral("title"), pane.title},
      {QStringLiteral("pwd"), pane.pwd},
      {QStringLiteral("processName"), pane.processName},
      {QStringLiteral("positionTag"),
       formatPositionTag(colIdx, static_cast<int>(m_columns.size()), rowIdx,
                         static_cast<int>(m_columns[colIdx].panes.size()))},
      {QStringLiteral("heightRatio"), pane.heightRatio},
      {QStringLiteral("computedHeight"), rowHeight(colIdx, rowIdx)},
      {QStringLiteral("isActive"), pane.id == m_activePaneId},
      {QStringLiteral("isVisible"), pane.isVisible},
      {QStringLiteral("isZoomed"), pane.isZoomed},
      {QStringLiteral("hasAlert"), pane.hasAlert},
      {QStringLiteral("showHeader"), showHdr},
      {QStringLiteral("showBorder"), split},
  };
}

QVariantList WorklaneModel::buildPanesVariantList(int colIdx) const {
  QVariantList out;
  if (colIdx < 0 || colIdx >= m_columns.size()) {
    return out;
  }
  const auto &panes = m_columns[colIdx].panes;
  out.reserve(panes.size());
  for (const PaneEntry &pane : panes) {
    out.append(pane.id);
  }
  return out;
}

QVariantMap WorklaneModel::paneInfo(quint64 paneId) const {
  const PaneLocation loc = locatePane(paneId);
  if (!loc.isValid()) {
    return {};
  }
  return buildPaneVariantMap(loc.colIdx, loc.rowIdx);
}

QString WorklaneModel::paneTitle(quint64 paneId) const {
  const PaneEntry *entry = findPaneEntry(paneId);
  return entry ? entry->title : QString();
}

QString WorklaneModel::panePwd(quint64 paneId) const {
  const PaneEntry *entry = findPaneEntry(paneId);
  return entry ? entry->pwd : QString();
}

QString WorklaneModel::paneProcessName(quint64 paneId) const {
  const PaneEntry *entry = findPaneEntry(paneId);
  return entry ? entry->processName : QString();
}

bool WorklaneModel::isPaneHidden(quint64 paneId) const {
  const PaneEntry *entry = findPaneEntry(paneId);
  return entry ? !entry->isVisible : false;
}

bool WorklaneModel::isPaneZoomed(quint64 paneId) const {
  const PaneEntry *entry = findPaneEntry(paneId);
  return entry ? entry->isZoomed : false;
}

bool WorklaneModel::paneHasAlert(quint64 paneId) const {
  const PaneEntry *entry = findPaneEntry(paneId);
  return entry ? entry->hasAlert : false;
}

void WorklaneModel::setPaneTitle(quint64 paneId, const QString &title) {
  PaneEntry *entry = findPaneEntry(paneId);
  if (!entry || entry->title == title) {
    return;
  }
  entry->title = title;
  if (paneId == m_activePaneId) {
    m_activeTitle = title;
    emit titleChanged(m_activeTitle);
  }
  emit paneMetadataChanged(paneId);
}

void WorklaneModel::setPanePwd(quint64 paneId, const QString &pwd) {
  PaneEntry *entry = findPaneEntry(paneId);
  if (!entry || entry->pwd == pwd) {
    return;
  }
  entry->pwd = pwd;
  emit paneMetadataChanged(paneId);
}

void WorklaneModel::setPaneProcessName(quint64 paneId,
                                       const QString &processName) {
  PaneEntry *entry = findPaneEntry(paneId);
  if (!entry || entry->processName == processName) {
    return;
  }
  entry->processName = processName;
  emit paneMetadataChanged(paneId);
}

int WorklaneModel::maxColumnWidth(int viewportW) {
  if (viewportW <= 0) {
    return kMinColumnWidth;
  }
  return std::max(kMinPaneWidth,
                  static_cast<int>(viewportW * kMaxColumnRatio));
}

int WorklaneModel::minColumnWidth(int viewportW) {
  return std::min(kMinColumnWidth, maxColumnWidth(viewportW));
}

int WorklaneModel::computeColumnWidth(double ratio, int viewportW) {
  const int minW = minColumnWidth(viewportW);
  const int maxW = maxColumnWidth(viewportW);
  if (viewportW <= 0) {
    return minW;
  }
  const int desired =
      static_cast<int>(ratio * viewportW + 1e-9) - kSeparatorWidth;
  return std::clamp(desired, minW, maxW);
}

QString WorklaneModel::formatPositionTag(int colIdx, int colCount, int rowIdx,
                                         int rowCount) {
  if (colCount > 1) {
    if (rowCount > 1) {
      return QStringLiteral("Col %1/%2 · %3/%4")
          .arg(colIdx + 1)
          .arg(colCount)
          .arg(rowIdx + 1)
          .arg(rowCount);
    }
    return QStringLiteral("Col %1/%2").arg(colIdx + 1).arg(colCount);
  }
  if (rowCount > 1) {
    return QStringLiteral("Split %1/%2").arg(rowIdx + 1).arg(rowCount);
  }
  return QString();
}

void WorklaneModel::setViewportSize(int width, int height) {
  const int newW = std::max(0, width);
  const int newH = std::max(0, height);
  if (m_viewportWidth == newW && m_viewportHeight == newH) {
    return;
  }
  m_viewportWidth = newW;
  m_viewportHeight = newH;
  updateCanvasLayout();
}

int WorklaneModel::columnX(int colIdx) const {
  if (colIdx < 0 || colIdx >= m_columns.size()) {
    return 0;
  }
  return m_columns[colIdx].computedX;
}

int WorklaneModel::columnWidth(int colIdx) const {
  if (colIdx < 0 || colIdx >= m_columns.size()) {
    return 0;
  }
  return m_columns[colIdx].computedWidth;
}

double WorklaneModel::columnRatio(int colIdx) const {
  if (colIdx < 0 || colIdx >= m_columns.size()) {
    return 0.0;
  }
  return m_columns[colIdx].widthRatio;
}

int WorklaneModel::separatorX(int colIdx) const {
  if (m_columns.size() <= 1 || colIdx < 0 || colIdx >= m_columns.size()) {
    return -1;
  }
  return m_columns[colIdx].computedX + m_columns[colIdx].computedWidth;
}

int WorklaneModel::rowHeight(int colIdx, int rowIdx) const {
  if (colIdx < 0 || colIdx >= m_columns.size()) {
    return 0;
  }
  const auto &panes = m_columns[colIdx].panes;
  if (rowIdx < 0 || rowIdx >= panes.size()) {
    return 0;
  }
  if (m_viewportHeight <= 0) {
    return 0;
  }
  if (!panes[rowIdx].isVisible) {
    return 0;
  }
  if (panes[rowIdx].isZoomed || panes.size() == 1) {
    return m_viewportHeight;
  }

  double sum = 0.0;
  for (const PaneEntry &p : panes) {
    if (p.isVisible) {
      sum += std::max(0.0, p.heightRatio);
    }
  }
  if (sum <= 1e-9) {
    return m_viewportHeight / static_cast<int>(panes.size());
  }

  int used = 0;
  int lastVisibleIdx = -1;
  for (int i = 0; i < panes.size(); ++i) {
    if (panes[i].isVisible) {
      lastVisibleIdx = i;
    }
  }
  for (int i = 0; i < panes.size(); ++i) {
    if (!panes[i].isVisible) {
      continue;
    }
    const int h = static_cast<int>(
        std::floor((panes[i].heightRatio / sum) * m_viewportHeight));
    if (i == rowIdx) {
      if (i == lastVisibleIdx) {
        return std::max(0, m_viewportHeight - used);
      }
      return std::max(0, h);
    }
    used += std::max(0, h);
  }
  return 0;
}

double WorklaneModel::rowHeightRatio(int colIdx, int rowIdx) const {
  if (colIdx < 0 || colIdx >= m_columns.size()) {
    return 0.0;
  }
  const auto &panes = m_columns[colIdx].panes;
  if (rowIdx < 0 || rowIdx >= panes.size()) {
    return 0.0;
  }
  return panes[rowIdx].heightRatio;
}

void WorklaneModel::setColumnWidth(int colIdx, int width) {
  const int n = static_cast<int>(m_columns.size());
  if (colIdx < 0 || colIdx >= n || n <= 1 || m_viewportWidth <= 0) {
    return;
  }
  const int minW = minColumnWidth(m_viewportWidth);
  const int maxW = maxColumnWidth(m_viewportWidth);
  if (minW >= maxW) {
    return;
  }

  QList<int> widths;
  widths.reserve(n);
  int curTotal = n * kSeparatorWidth;
  for (int i = 0; i < n; ++i) {
    const int w = computeColumnWidth(m_columns[i].widthRatio, m_viewportWidth);
    widths.append(w);
    curTotal += w;
  }

  const int clampedW = std::clamp(width, minW, maxW);
  const int delta = clampedW - widths[colIdx];
  const auto growInto = [&](int idx, int amount) -> int {
    if (amount <= 0 || idx < 0 || idx >= n || idx == colIdx) {
      return amount;
    }
    const int add = std::min(amount, std::max(0, maxW - widths[idx]));
    widths[idx] += add;
    return amount - add;
  };
  const auto absorbDeficit = [&](int deficit) {
    if (deficit <= 0) {
      return;
    }
    if (colIdx + 1 < n) {
      for (int i = colIdx + 1; i < n && deficit > 0; ++i) {
        deficit = growInto(i, deficit);
      }
      for (int i = colIdx - 1; i >= 0 && deficit > 0; --i) {
        deficit = growInto(i, deficit);
      }
    } else {
      for (int i = colIdx - 1; i >= 0 && deficit > 0; --i) {
        deficit = growInto(i, deficit);
      }
    }
    if (deficit > 0) {
      widths[colIdx] = std::min(maxW, widths[colIdx] + deficit);
    }
  };

  if (curTotal <= m_viewportWidth && colIdx + 1 < n) {
    // Classic split divider feel when fitted: transfer width with neighbor,
    // transitioning smoothly into scrollable overflow past minW.
    widths[colIdx] = clampedW;
    if (delta < 0) {
      int deficit = -delta + std::max(0, m_viewportWidth - curTotal);
      absorbDeficit(deficit);
    } else if (delta > 0) {
      const int shrinkable = std::max(0, widths[colIdx + 1] - minW);
      const int take = std::min(delta, shrinkable);
      widths[colIdx + 1] -= take;
    }
  } else {
    // Overflowing strip or trailing separator: allow free widening into scroll,
    // but absorb any deficit into neighbors so totalW never drops below viewportWidth.
    widths[colIdx] = clampedW;
    int newTotal = n * kSeparatorWidth;
    for (int w : widths) {
      newTotal += w;
    }
    if (newTotal < m_viewportWidth) {
      absorbDeficit(m_viewportWidth - newTotal);
    }
  }

  for (int i = 0; i < n; ++i) {
    m_columns[i].widthRatio =
        static_cast<double>(widths[i] + kSeparatorWidth) / m_viewportWidth;
  }
  updateCanvasLayout();
}

void WorklaneModel::setRowHeights(int colIdx, const QList<int> &heights) {
  if (colIdx < 0 || colIdx >= m_columns.size()) {
    return;
  }
  auto &panes = m_columns[colIdx].panes;
  if (heights.size() != panes.size() || panes.isEmpty()) {
    return;
  }
  double total = 0.0;
  for (int h : heights) {
    total += std::max(1, h);
  }
  for (int i = 0; i < panes.size(); ++i) {
    panes[i].heightRatio = static_cast<double>(std::max(1, heights[i])) / total;
  }
  emit layoutChanged();
}

void WorklaneModel::setSplitHeightRatio(int colIdx, int rowIdx,
                                        double newRatio) {
  if (colIdx < 0 || colIdx >= m_columns.size()) {
    return;
  }
  auto &panes = m_columns[colIdx].panes;
  if (panes.size() <= 1 || rowIdx < 0 || rowIdx >= panes.size() - 1) {
    return;
  }
  const double pairSum = panes[rowIdx].heightRatio + panes[rowIdx + 1].heightRatio;
  const double minR = std::min(kMinSplitHeightRatio, pairSum * 0.5);
  const double clamped = std::clamp(newRatio, minR, pairSum - minR);
  panes[rowIdx].heightRatio = clamped;
  panes[rowIdx + 1].heightRatio = pairSum - clamped;
  emit layoutChanged();
}

void WorklaneModel::recomputeLayoutGeometry() {
  if (m_viewportWidth <= 0 || m_columns.isEmpty()) {
    m_canvasWidth = std::max(0, m_viewportWidth);
    return;
  }

  int totalW = 0;
  if (m_columns.size() == 1) {
    m_columns[0].computedX = 0;
    m_columns[0].computedWidth = m_viewportWidth;
    totalW = m_viewportWidth;
  } else {
    QList<int> colWidths;
    colWidths.reserve(m_columns.size());
    double totalRatio = 0.0;

    for (const ColumnEntry &col : m_columns) {
      totalRatio += col.widthRatio;
      const int colW = computeColumnWidth(col.widthRatio, m_viewportWidth);
      colWidths.append(colW);
      totalW += colW;
    }
    totalW += static_cast<int>(m_columns.size()) * kSeparatorWidth;

    const int maxW = maxColumnWidth(m_viewportWidth);
    if (totalW < m_viewportWidth) {
      int rem = m_viewportWidth - totalW;
      double eligibleRatio = 0.0;
      for (int i = 0; i < colWidths.size(); ++i) {
        if (colWidths[i] < maxW) {
          eligibleRatio += std::max(0.0, m_columns[i].widthRatio);
        }
      }
      if (eligibleRatio > 1e-9) {
        const int targetRem = rem;
        for (int i = 0; i < colWidths.size() && rem > 0; ++i) {
          if (colWidths[i] >= maxW) {
            continue;
          }
          const int share = static_cast<int>(std::floor(
              targetRem * (std::max(0.0, m_columns[i].widthRatio) / eligibleRatio)));
          const int add = std::min({share, rem, maxW - colWidths[i]});
          colWidths[i] += add;
          rem -= add;
          totalW += add;
        }
      }
      // Distribute any remaining rounding pixels across columns with headroom.
      while (rem > 0) {
        int addedAny = 0;
        for (int i = static_cast<int>(colWidths.size()) - 1; i >= 0 && rem > 0; --i) {
          if (colWidths[i] < maxW) {
            ++colWidths[i];
            ++totalW;
            --rem;
            ++addedAny;
          }
        }
        if (addedAny == 0) {
          break;
        }
      }
    }

    int x = 0;
    for (int i = 0; i < m_columns.size(); ++i) {
      m_columns[i].computedX = x;
      m_columns[i].computedWidth = colWidths[i];
      x += colWidths[i] + kSeparatorWidth;
    }
  }

  m_canvasWidth = std::max(totalW, m_viewportWidth);
}

void WorklaneModel::updateCanvasLayout() {
  recomputeLayoutGeometry();
  emitAllColumnsChanged(
      {WidthRatioRole, ComputedWidthRole, ComputedXRole, SeparatorXRole});
  emit layoutChanged();
}

void WorklaneModel::emitAllColumnsChanged(const QList<int> &roles) {
  if (!m_columns.isEmpty()) {
    emit dataChanged(index(0, 0),
                     index(static_cast<int>(m_columns.size()) - 1, 0), roles);
  }
}

void WorklaneModel::equalizeColumnLocked(int colIdx) {
  if (colIdx < 0 || colIdx >= m_columns.size()) {
    return;
  }
  auto &panes = m_columns[colIdx].panes;
  if (panes.isEmpty()) {
    return;
  }
  const double equal = 1.0 / static_cast<double>(panes.size());
  for (PaneEntry &p : panes) {
    p.heightRatio = equal;
  }
}

QString WorklaneModel::resolveSplitDir(const QString &initialDir,
                                       quint64 fallbackPaneId,
                                       bool allowInherit) const {
  QString dir = initialDir.trimmed();
  if (!dir.isEmpty()) {
    return dir;
  }
  if (allowInherit && fallbackPaneId != 0) {
    const bool inherit =
        m_config ? m_config->newSplitInheritsPwd() : true;
    if (inherit) {
      dir = panePwd(fallbackPaneId);
    }
  }
  return dir.isEmpty() ? QDir::homePath() : dir;
}

std::shared_ptr<TerminalSession>
WorklaneModel::createSession(const QString &initialDir) const {
  if (m_sessionFactory) {
    return m_sessionFactory(initialDir);
  }
  return nullptr;
}

void WorklaneModel::wireSession(PaneEntry &entry) {
  unwireSession(entry);
  if (!entry.session) {
    return;
  }
  const quint64 paneId = entry.id;
  TerminalSession *raw = entry.session.get();

  entry.connections.append(
      connect(raw, &TerminalSession::titleChanged, this,
              [this, paneId](const QString &title) {
                setPaneTitle(paneId, title);
              }));
  entry.connections.append(
      connect(raw, &TerminalSession::pwdChanged, this,
              [this, paneId](const QString &pwd) {
                bool metaChanged = false;
                if (PaneEntry *p = findPaneEntry(paneId)) {
                  const bool pwdDiff = (p->pwd != pwd);
                  if (pwdDiff) {
                    p->pwd = pwd;
                    metaChanged = true;
                  }
                  if (p->session && (pwdDiff || p->processName.isEmpty())) {
                    const QString proc = p->session->processName();
                    if (p->processName != proc) {
                      p->processName = proc;
                      metaChanged = true;
                    }
                  }
                }
                if (metaChanged) {
                  emit paneMetadataChanged(paneId);
                }
              }));
  entry.connections.append(
      connect(raw, &TerminalSession::bell, this, [this, paneId]() {
        if (paneId != m_activePaneId) {
          markPaneAlert(paneId, true);
        }
        emit bellAlert(paneId);
      }));
  entry.connections.append(
      connect(raw, &TerminalSession::desktopNotification, this,
              [this, paneId](const QString &title, const QString &body) {
                if (paneId != m_activePaneId) {
                  markPaneAlert(paneId, true);
                }
                emit desktopNotificationAlert(paneId, title, body);
              }));
  entry.connections.append(
      connect(raw, &TerminalSession::childExited, this,
              [this, paneId](int) { closePane(paneId); }));
}

void WorklaneModel::unwireSession(PaneEntry &entry) {
  for (const QMetaObject::Connection &c : entry.connections) {
    disconnect(c);
  }
  entry.connections.clear();
}

quint64 WorklaneModel::addColumn(const QString &initialDir) {
  return addColumn(initialDir, nullptr);
}

quint64
WorklaneModel::addColumn(const QString &initialDir,
                         std::shared_ptr<TerminalSession> injectedSession) {
  const int currentCol = columnIndexOf(m_activePaneId);
  return addColumnAfter(currentCol, initialDir, std::move(injectedSession));
}

quint64 WorklaneModel::addColumnAfter(int targetColIdx,
                                      const QString &initialDir) {
  return addColumnAfter(targetColIdx, initialDir, nullptr);
}

quint64 WorklaneModel::addColumnAfter(
    int targetColIdx, const QString &initialDir,
    std::shared_ptr<TerminalSession> injectedSession) {
  const QString dir =
      resolveSplitDir(initialDir, m_activePaneId, !m_columns.isEmpty());
  int insertIdx = static_cast<int>(m_columns.size());
  if (targetColIdx >= 0 && targetColIdx < m_columns.size()) {
    insertIdx = targetColIdx + 1;
  }

  DetachedPane pane;
  pane.id = nextGlobalId();
  pane.session =
      injectedSession ? std::move(injectedSession) : createSession(dir);
  pane.pwd = pane.session && !pane.session->currentWorkingDirectory().isEmpty()
                 ? pane.session->currentWorkingDirectory()
                 : dir;
  pane.title = pane.session ? pane.session->title() : QString();
  pane.processName = pane.session ? pane.session->processName() : QString();

  attachPaneAsColumn(std::move(pane), insertIdx);
  return m_columns[std::clamp(insertIdx, 0,
                              static_cast<int>(m_columns.size()) - 1)]
      .panes.first()
      .id;
}

quint64 WorklaneModel::splitCurrentVertical(const QString &initialDir) {
  return splitVertical(m_activePaneId, initialDir);
}

quint64 WorklaneModel::splitVertical(quint64 targetPaneId,
                                     const QString &initialDir) {
  return splitVertical(targetPaneId, initialDir, nullptr);
}

quint64
WorklaneModel::splitVertical(quint64 targetPaneId, const QString &initialDir,
                             std::shared_ptr<TerminalSession> injectedSession) {
  if (targetPaneId == 0) {
    targetPaneId = m_activePaneId;
  }
  const PaneLocation loc = locatePane(targetPaneId);
  if (!loc.isValid()) {
    return addColumn(initialDir, std::move(injectedSession));
  }

  const QString dir = resolveSplitDir(initialDir, targetPaneId, true);
  DetachedPane pane;
  pane.id = nextGlobalId();
  pane.session =
      injectedSession ? std::move(injectedSession) : createSession(dir);
  pane.pwd = pane.session && !pane.session->currentWorkingDirectory().isEmpty()
                 ? pane.session->currentWorkingDirectory()
                 : dir;
  pane.title = pane.session ? pane.session->title() : QString();
  pane.processName = pane.session ? pane.session->processName() : QString();

  const quint64 newId = pane.id;
  attachPaneToColumn(std::move(pane), loc.colIdx, loc.rowIdx + 1);
  return newId;
}

DetachedPane WorklaneModel::detachPane(quint64 paneId) {
  const PaneLocation loc = locatePane(paneId);
  if (!loc.isValid()) {
    return {};
  }

  if (m_zoomedPaneId != 0) {
    unzoom();
  }

  ColumnEntry &col = m_columns[loc.colIdx];
  PaneEntry entry = std::move(col.panes[loc.rowIdx]);
  unwireSession(entry);

  const bool wasActive = (m_activePaneId == paneId);
  if (wasActive) {
    m_activePaneId = 0;
  }

  quint64 nextPaneId = 0;
  if (col.panes.size() > 1) {
    const int nextRow =
        (loc.rowIdx + 1 < col.panes.size()) ? (loc.rowIdx + 1) : (loc.rowIdx - 1);
    if (nextRow >= 0 && nextRow < col.panes.size()) {
      nextPaneId = col.panes[nextRow].id;
    }
  } else if (m_columns.size() > 1) {
    const int nextCol =
        (loc.colIdx + 1 < m_columns.size()) ? (loc.colIdx + 1) : (loc.colIdx - 1);
    if (nextCol >= 0 && nextCol < m_columns.size() &&
        !m_columns[nextCol].panes.isEmpty()) {
      nextPaneId = m_columns[nextCol].panes.first().id;
    }
  }

  DetachedPane out;
  out.id = entry.id;
  out.session = std::move(entry.session);
  out.title = std::move(entry.title);
  out.pwd = std::move(entry.pwd);
  out.processName = std::move(entry.processName);
  out.hasAlert = entry.hasAlert;

  col.panes.removeAt(loc.rowIdx);

  if (col.panes.isEmpty()) {
    beginRemoveRows(QModelIndex(), loc.colIdx, loc.colIdx);
    m_columns.removeAt(loc.colIdx);
    endRemoveRows();

    if (m_columns.size() >= 2) {
      double totalRatio = 0.0;
      for (const ColumnEntry &c : m_columns) {
        totalRatio += std::max(0.0, c.widthRatio);
      }
      if (totalRatio > 1e-9 && totalRatio < 1.0 - 1e-6) {
        const double scale = 1.0 / totalRatio;
        for (ColumnEntry &c : m_columns) {
          c.widthRatio = std::clamp(c.widthRatio * scale, 0.0, 1.0);
        }
      }
    }
  } else {
    equalizeColumnLocked(loc.colIdx);
    const QModelIndex colMi = index(loc.colIdx, 0);
    emit dataChanged(colMi, colMi, {RowCountRole, PanesRole});
  }

  recomputeLayoutGeometry();
  emitAllColumnsChanged(
      {WidthRatioRole, ComputedWidthRole, ComputedXRole, SeparatorXRole});
  emit layoutChanged();
  if (out.hasAlert) {
    emit alertsChanged();
  }

  if (m_columns.isEmpty()) {
    m_activePaneId = 0;
    m_activeTitle.clear();
    emit activePaneChanged(0);
    QTimer::singleShot(0, this, [this]() {
      if (m_columns.isEmpty()) {
        emit empty();
      }
    });
  } else if (wasActive && nextPaneId != 0) {
    setActivePane(nextPaneId);
  } else if (m_activePaneId != 0) {
    emit ensurePaneVisibleRequested(m_activePaneId);
  }

  return out;
}

void WorklaneModel::attachPaneAsColumn(DetachedPane pane, int colIndex) {
  if (!pane.isValid()) {
    return;
  }
  if (m_zoomedPaneId != 0) {
    unzoom();
  }

  ColumnEntry col;
  col.id = nextGlobalId();
  col.widthRatio = kDefaultColumnRatio;

  PaneEntry entry;
  entry.id = pane.id;
  entry.session = std::move(pane.session);
  entry.title = std::move(pane.title);
  entry.pwd = std::move(pane.pwd);
  entry.processName = std::move(pane.processName);
  entry.heightRatio = 1.0;
  entry.hasAlert = pane.hasAlert;
  entry.isVisible = true;
  entry.isZoomed = false;

  const quint64 paneId = entry.id;
  col.panes.append(std::move(entry));

  int insertIdx = 0;
  if (m_columns.isEmpty()) {
    insertIdx = 0;
  } else {
    if (m_columns.size() == 1) {
      // Transitioning from single full-width column to multi-column starts 50/50.
      m_columns[0].widthRatio = kDefaultColumnRatio;
    }
    insertIdx = std::clamp(colIndex, 0, static_cast<int>(m_columns.size()));
  }

  beginInsertRows(QModelIndex(), insertIdx, insertIdx);
  m_columns.insert(insertIdx, std::move(col));
  endInsertRows();

  wireSession(m_columns[insertIdx].panes.first());

  recomputeLayoutGeometry();
  emitAllColumnsChanged(
      {WidthRatioRole, ComputedWidthRole, ComputedXRole, SeparatorXRole});
  emit layoutChanged();
  setActivePane(paneId);
}

void WorklaneModel::attachPaneToColumn(DetachedPane pane, int colIndex,
                                       int rowIndex) {
  if (!pane.isValid()) {
    return;
  }
  if (m_columns.isEmpty()) {
    attachPaneAsColumn(std::move(pane), 0);
    return;
  }
  if (m_zoomedPaneId != 0) {
    unzoom();
  }

  const int validColIdx =
      std::clamp(colIndex, 0, static_cast<int>(m_columns.size()) - 1);
  ColumnEntry &col = m_columns[validColIdx];

  PaneEntry entry;
  entry.id = pane.id;
  entry.session = std::move(pane.session);
  entry.title = std::move(pane.title);
  entry.pwd = std::move(pane.pwd);
  entry.processName = std::move(pane.processName);
  entry.heightRatio = 1.0;
  entry.hasAlert = pane.hasAlert;
  entry.isVisible = true;
  entry.isZoomed = false;

  const quint64 paneId = entry.id;
  const int validRowIdx =
      std::clamp(rowIndex, 0, static_cast<int>(col.panes.size()));
  col.panes.insert(validRowIdx, std::move(entry));
  wireSession(col.panes[validRowIdx]);

  equalizeColumnLocked(validColIdx);
  const QModelIndex colMi = index(validColIdx, 0);
  emit dataChanged(colMi, colMi, {RowCountRole, PanesRole});
  recomputeLayoutGeometry();
  emitAllColumnsChanged(
      {WidthRatioRole, ComputedWidthRole, ComputedXRole, SeparatorXRole});
  emit layoutChanged();
  setActivePane(paneId);
}

bool WorklaneModel::closeActivePane() {
  return m_activePaneId != 0 ? closePane(m_activePaneId) : false;
}

bool WorklaneModel::closePane(quint64 paneId) {
  DetachedPane detached = detachPane(paneId);
  if (!detached.isValid()) {
    return false;
  }
  if (detached.session) {
    detached.session->close();
  }
  return true;
}

void WorklaneModel::focusLeftColumn() {
  if (m_columns.size() <= 1 || m_activePaneId == 0) {
    return;
  }
  const int idx = columnIndexOf(m_activePaneId);
  if (idx > 0 && !m_columns[idx - 1].panes.isEmpty()) {
    setActivePane(m_columns[idx - 1].panes.first().id);
  }
}

void WorklaneModel::focusRightColumn() {
  if (m_columns.size() <= 1 || m_activePaneId == 0) {
    return;
  }
  const int idx = columnIndexOf(m_activePaneId);
  if (idx >= 0 && idx < m_columns.size() - 1 &&
      !m_columns[idx + 1].panes.isEmpty()) {
    setActivePane(m_columns[idx + 1].panes.first().id);
  }
}

void WorklaneModel::focusUpSplit() {
  if (m_activePaneId == 0) {
    return;
  }
  const PaneLocation loc = locatePane(m_activePaneId);
  if (!loc.isValid() || m_columns[loc.colIdx].panes.size() <= 1) {
    return;
  }
  unzoom();
  if (loc.rowIdx > 0) {
    setActivePane(m_columns[loc.colIdx].panes[loc.rowIdx - 1].id);
  }
}

void WorklaneModel::focusDownSplit() {
  if (m_activePaneId == 0) {
    return;
  }
  const PaneLocation loc = locatePane(m_activePaneId);
  if (!loc.isValid() || m_columns[loc.colIdx].panes.size() <= 1) {
    return;
  }
  unzoom();
  if (loc.rowIdx < m_columns[loc.colIdx].panes.size() - 1) {
    setActivePane(m_columns[loc.colIdx].panes[loc.rowIdx + 1].id);
  }
}

void WorklaneModel::equalizeSplits() {
  if (m_columns.isEmpty()) {
    return;
  }
  if (m_columns.size() > 1) {
    const double equalRatio = 1.0 / static_cast<double>(m_columns.size());
    for (ColumnEntry &col : m_columns) {
      col.widthRatio = equalRatio;
    }
  }
  for (int i = 0; i < m_columns.size(); ++i) {
    equalizeColumnLocked(i);
  }
  updateCanvasLayout();
}

void WorklaneModel::unzoom() {
  if (m_zoomedPaneId == 0) {
    return;
  }
  for (ColumnEntry &col : m_columns) {
    for (PaneEntry &p : col.panes) {
      p.isVisible = true;
      p.isZoomed = false;
    }
  }
  m_zoomedPaneId = 0;
  emit zoomChanged(0);
  emit layoutChanged();
}

void WorklaneModel::toggleSplitZoom() {
  if (m_zoomedPaneId != 0) {
    unzoom();
    return;
  }
  if (m_activePaneId == 0) {
    return;
  }
  const PaneLocation loc = locatePane(m_activePaneId);
  if (!loc.isValid() || m_columns[loc.colIdx].panes.size() <= 1) {
    return;
  }
  ColumnEntry &col = m_columns[loc.colIdx];
  for (int i = 0; i < col.panes.size(); ++i) {
    const bool isTarget = (i == loc.rowIdx);
    col.panes[i].isVisible = isTarget;
    col.panes[i].isZoomed = isTarget;
  }
  m_zoomedPaneId = m_activePaneId;
  emit zoomChanged(m_zoomedPaneId);
  emit layoutChanged();
}

void WorklaneModel::setActivePane(quint64 paneId) {
  if (m_activePaneId == paneId) {
    return;
  }
  if (paneId != 0 && !containsPane(paneId)) {
    return;
  }
  m_activePaneId = paneId;
  if (PaneEntry *entry = findPaneEntry(m_activePaneId)) {
    const bool clearedAlert = entry->hasAlert;
    entry->hasAlert = false;
    m_activeTitle = entry->title;
    if (clearedAlert) {
      emit alertsChanged();
    }
    emit activePaneChanged(m_activePaneId);
    emit titleChanged(m_activeTitle);
    emit ensurePaneVisibleRequested(m_activePaneId);
  } else {
    m_activeTitle.clear();
    emit activePaneChanged(0);
    emit titleChanged(m_activeTitle);
  }
}

void WorklaneModel::markPaneAlert(quint64 paneId, bool alert) {
  PaneEntry *entry = findPaneEntry(paneId);
  if (!entry || entry->hasAlert == alert) {
    return;
  }
  entry->hasAlert = alert;
  emit alertsChanged();
}

void WorklaneModel::clearPaneAlert(quint64 paneId) {
  markPaneAlert(paneId, false);
}

} // namespace khostty::model
