#pragma once

#include "vt/terminal_session.h"

#include <QAbstractListModel>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>

namespace khostty {
class KhosttyConfig;
}

namespace khostty::model {

using khostty::vt::TerminalSession;

/**
 * Factory callback creating a TerminalSession for a new pane.
 * May return nullptr in unit tests so layout/model tests run without spawning PTYs.
 */
using SessionFactory =
    std::function<std::shared_ptr<TerminalSession>(const QString &initialDir)>;

struct DetachedPane {
  quint64 id = 0;
  std::shared_ptr<TerminalSession> session;
  QString title;
  QString pwd;
  QString processName;
  bool hasAlert = false;

  [[nodiscard]] bool isValid() const { return id != 0; }
};

/**
 * Headless data model for a single tab's Worklane canvas.
 *
 * GOLDEN INVARIANT: WorklaneModel OWNS std::shared_ptr<TerminalSession> for
 * every pane. QML TerminalItem holds only a non-owning pointer or weak ref.
 */
class WorklaneModel : public QAbstractListModel {
  Q_OBJECT

  Q_PROPERTY(int columnCount READ columnCount NOTIFY layoutChanged)
  Q_PROPERTY(int paneCount READ paneCount NOTIFY layoutChanged)
  Q_PROPERTY(quint64 activePaneId READ activePaneId NOTIFY activePaneChanged)
  Q_PROPERTY(QString activeTitle READ activeTitle NOTIFY titleChanged)
  Q_PROPERTY(bool hasAnySplit READ hasAnySplit NOTIFY layoutChanged)
  Q_PROPERTY(bool hasAnyAlert READ hasAnyAlert NOTIFY alertsChanged)
  Q_PROPERTY(quint64 zoomedPaneId READ zoomedPaneId NOTIFY zoomChanged)
  Q_PROPERTY(int viewportWidth READ viewportWidth NOTIFY layoutChanged)
  Q_PROPERTY(int viewportHeight READ viewportHeight NOTIFY layoutChanged)
  Q_PROPERTY(int canvasWidth READ canvasWidth NOTIFY layoutChanged)
  Q_PROPERTY(QString sessionDomain READ sessionDomain WRITE setSessionDomain
                 NOTIFY sessionDomainChanged)
  Q_PROPERTY(int separatorWidth READ separatorWidth CONSTANT)

public:
  static constexpr int kMinPaneWidth = 200;
  static constexpr int kMinColumnWidth = 280;
  static constexpr int kSeparatorWidth = 8;
  static constexpr double kDefaultColumnRatio = 0.5;
  static constexpr double kMaxColumnRatio = 0.9;

  enum Roles {
    ColumnIdRole = Qt::UserRole + 1,
    WidthRatioRole,
    ComputedWidthRole,
    ComputedXRole,
    SeparatorXRole,
    RowCountRole,
    PanesRole,
  };
  Q_ENUM(Roles)

  explicit WorklaneModel(QObject *parent = nullptr,
                         const QString &initialDir = QString(),
                         SessionFactory factory = {},
                         bool createInitialColumn = true,
                         std::shared_ptr<TerminalSession> initialSession = nullptr);
  ~WorklaneModel() override;

  // QAbstractListModel (rows = columns)
  int rowCount(const QModelIndex &parent = QModelIndex()) const override;
  QVariant data(const QModelIndex &index,
                int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;

  // Configuration / factories
  void setSessionFactory(SessionFactory factory);
  void setConfig(KhosttyConfig *config);
  [[nodiscard]] int separatorWidth() const { return kSeparatorWidth; }

  // Session domain compatibility (local today; SSH/tmux-CC host key tomorrow)
  [[nodiscard]] QString sessionDomain() const { return m_sessionDomain; }
  void setSessionDomain(const QString &domain);
  [[nodiscard]] bool canAcceptPaneFrom(const WorklaneModel *source) const;

  // Queries
  [[nodiscard]] int columnCount() const;
  [[nodiscard]] int rowCountInColumn(int colIdx) const;
  [[nodiscard]] int paneCount() const;
  [[nodiscard]] quint64 activePaneId() const { return m_activePaneId; }
  [[nodiscard]] QString activeTitle() const { return m_activeTitle; }
  [[nodiscard]] QString displayTitle(
      const QString &fallback = QStringLiteral("Terminal")) const;
  [[nodiscard]] bool hasAnySplit() const;
  [[nodiscard]] bool hasAnyAlert() const;
  [[nodiscard]] quint64 zoomedPaneId() const { return m_zoomedPaneId; }
  [[nodiscard]] bool showHeader(bool showHeaderOnlyOnSplit = true) const;
  [[nodiscard]] bool showWorklaneScrollbar(bool prefEnabled) const;

  [[nodiscard]] quint64 paneIdAt(int colIdx, int rowIdx) const;
  [[nodiscard]] QList<quint64> allPaneIds() const;
  [[nodiscard]] int columnIndexOf(quint64 paneId) const;
  [[nodiscard]] int rowIndexOf(quint64 paneId) const;
  [[nodiscard]] bool containsPane(quint64 paneId) const;

  [[nodiscard]] std::shared_ptr<TerminalSession> sessionForPane(quint64 paneId) const;
  Q_INVOKABLE QObject *sessionObject(quint64 paneId) const;
  Q_INVOKABLE QVariantMap paneInfo(quint64 paneId) const;
  [[nodiscard]] QString paneTitle(quint64 paneId) const;
  [[nodiscard]] QString panePwd(quint64 paneId) const;
  [[nodiscard]] QString paneProcessName(quint64 paneId) const;
  [[nodiscard]] bool isPaneHidden(quint64 paneId) const;
  [[nodiscard]] bool isPaneZoomed(quint64 paneId) const;
  [[nodiscard]] bool paneHasAlert(quint64 paneId) const;

  // Test / metadata helpers (also updated automatically from TerminalSession signals)
  void setPaneTitle(quint64 paneId, const QString &title);
  void setPanePwd(quint64 paneId, const QString &pwd);
  void setPaneProcessName(quint64 paneId, const QString &processName);

  // Geometry math (exact WorklaneView parity)
  Q_INVOKABLE void setViewportSize(int width, int height);
  [[nodiscard]] int viewportWidth() const { return m_viewportWidth; }
  [[nodiscard]] int viewportHeight() const { return m_viewportHeight; }
  [[nodiscard]] int canvasWidth() const { return m_canvasWidth; }
  [[nodiscard]] int columnX(int colIdx) const;
  [[nodiscard]] int columnWidth(int colIdx) const;
  [[nodiscard]] double columnRatio(int colIdx) const;
  [[nodiscard]] int separatorX(int colIdx) const;
  [[nodiscard]] int rowHeight(int colIdx, int rowIdx) const;
  [[nodiscard]] double rowHeightRatio(int colIdx, int rowIdx) const;

  Q_INVOKABLE void setColumnWidth(int colIdx, int width);
  Q_INVOKABLE void setRowHeights(int colIdx, const QList<int> &heights);
  Q_INVOKABLE void setSplitHeightRatio(int colIdx, int rowIdx, double newRatio);
  Q_INVOKABLE void updateCanvasLayout();

  static int maxColumnWidth(int viewportW);
  static int minColumnWidth(int viewportW);
  static int computeColumnWidth(double ratio, int viewportW);
  static QString formatPositionTag(int colIdx, int colCount, int rowIdx,
                                   int rowCount);

  // Mutations
  Q_INVOKABLE quint64 addColumn(const QString &initialDir = QString());
  quint64 addColumn(const QString &initialDir,
                    std::shared_ptr<TerminalSession> injectedSession);
  Q_INVOKABLE quint64 addColumnAfter(int targetColIdx,
                                     const QString &initialDir = QString());
  quint64 addColumnAfter(int targetColIdx, const QString &initialDir,
                         std::shared_ptr<TerminalSession> injectedSession);
  Q_INVOKABLE quint64 splitVertical(quint64 targetPaneId = 0,
                                    const QString &initialDir = QString());
  quint64 splitVertical(quint64 targetPaneId, const QString &initialDir,
                        std::shared_ptr<TerminalSession> injectedSession);
  Q_INVOKABLE quint64 splitCurrentVertical(const QString &initialDir = QString());
  Q_INVOKABLE bool closeActivePane();
  Q_INVOKABLE bool closePane(quint64 paneId);

  DetachedPane detachPane(quint64 paneId);
  void attachPaneAsColumn(DetachedPane pane, int colIndex);
  void attachPaneToColumn(DetachedPane pane, int colIndex, int rowIndex);

  // Focus & view actions
  Q_INVOKABLE void focusLeftColumn();
  Q_INVOKABLE void focusRightColumn();
  Q_INVOKABLE void focusUpSplit();
  Q_INVOKABLE void focusDownSplit();
  Q_INVOKABLE void equalizeSplits();
  Q_INVOKABLE void toggleSplitZoom();
  Q_INVOKABLE void unzoom();
  Q_INVOKABLE void setActivePane(quint64 paneId);

  // Alerts (bell / desktop notification)
  Q_INVOKABLE void markPaneAlert(quint64 paneId, bool alert = true);
  Q_INVOKABLE void clearPaneAlert(quint64 paneId);

signals:
  void activePaneChanged(quint64 paneId);
  void titleChanged(const QString &title);
  void layoutChanged();
  void zoomChanged(quint64 zoomedPaneId);
  void alertsChanged();
  void sessionDomainChanged(const QString &domain);
  void paneMetadataChanged(quint64 paneId);
  void ensurePaneVisibleRequested(quint64 paneId);
  void bellAlert(quint64 paneId);
  void desktopNotificationAlert(quint64 paneId, const QString &title,
                                const QString &body);
  void empty();

private:
  struct PaneEntry {
    quint64 id = 0;
    std::shared_ptr<TerminalSession> session;
    QString title;
    QString pwd;
    QString processName;
    double heightRatio = 1.0;
    bool hasAlert = false;
    bool isVisible = true;
    bool isZoomed = false;
    QList<QMetaObject::Connection> connections;
  };

  struct ColumnEntry {
    quint64 id = 0;
    double widthRatio = kDefaultColumnRatio;
    int computedWidth = 0;
    int computedX = 0;
    QList<PaneEntry> panes;
  };

  struct PaneLocation {
    int colIdx = -1;
    int rowIdx = -1;
    [[nodiscard]] bool isValid() const { return colIdx >= 0 && rowIdx >= 0; }
  };

  PaneLocation locatePane(quint64 paneId) const;
  PaneEntry *findPaneEntry(quint64 paneId);
  const PaneEntry *findPaneEntry(quint64 paneId) const;
  void wireSession(PaneEntry &entry);
  void unwireSession(PaneEntry &entry);
  void equalizeColumnLocked(int colIdx);
  QString resolveSplitDir(const QString &initialDir, quint64 fallbackPaneId,
                          bool allowInherit) const;
  std::shared_ptr<TerminalSession> createSession(const QString &initialDir) const;
  void recomputeLayoutGeometry();
  void emitAllColumnsChanged(const QList<int> &roles = {});
  QVariantList buildPanesVariantList(int colIdx) const;
  QVariantMap buildPaneVariantMap(int colIdx, int rowIdx) const;
  static quint64 nextGlobalId();

  QList<ColumnEntry> m_columns;
  quint64 m_activePaneId = 0;
  QString m_activeTitle;
  quint64 m_zoomedPaneId = 0;
  int m_viewportWidth = 0;
  int m_viewportHeight = 0;
  int m_canvasWidth = 0;
  QString m_sessionDomain = QStringLiteral("local");
  SessionFactory m_sessionFactory;
  KhosttyConfig *m_config = nullptr;
};

} // namespace khostty::model
