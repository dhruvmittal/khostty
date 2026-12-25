#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QString>

namespace khostty::model {

class WorkspaceModel;

/**
 * Flat list model of tab headers + lane cards for the QML Worklane Sidebar.
 */
class SidebarModel : public QAbstractListModel {
  Q_OBJECT
  Q_PROPERTY(int tabRowCount READ tabRowCount NOTIFY rebuilt)
  Q_PROPERTY(int laneRowCount READ laneRowCount NOTIFY rebuilt)
  Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged)

public:
  enum ItemType {
    TypeTab = 1,
    TypeLane = 2,
  };
  Q_ENUM(ItemType)

  enum Roles {
    ItemTypeRole = Qt::UserRole + 1,
    TitleRole,
    TabIndexRole,
    PaneIdRole,
    PaneCountRole,
    IsCurrentTabRole,
    PwdRole,
    ColTagRole,
    IsActiveRole,
    HasAlertRole,
  };
  Q_ENUM(Roles)

  explicit SidebarModel(WorkspaceModel *workspace, QObject *parent = nullptr);
  ~SidebarModel() override = default;

  // QAbstractListModel
  int rowCount(const QModelIndex &parent = QModelIndex()) const override;
  QVariant data(const QModelIndex &index,
                int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;

  [[nodiscard]] int tabRowCount() const { return m_tabRowCount; }
  [[nodiscard]] int laneRowCount() const { return m_laneRowCount; }
  [[nodiscard]] bool isActive() const { return m_active; }
  void setActive(bool active);

  Q_INVOKABLE void rebuild();
  Q_INVOKABLE void activateRow(int row);
  Q_INVOKABLE bool moveTab(int fromTabIndex, int toTabIndex);
  Q_INVOKABLE bool movePane(quint64 paneId, int targetTabIndex,
                            quint64 targetPaneId = 0, bool insertAfter = true,
                            bool stackUnder = false);
  Q_INVOKABLE bool canDropPaneOnRow(quint64 draggedPaneId, int targetRow) const;

  static QString formatPwd(const QString &fullPath);
  static QString resolveSemanticTitle(const QString &processName,
                                      const QString &rawTitle,
                                      const QString &fallback);

signals:
  void rebuilt();
  void activeChanged(bool active);

private:
  void scheduleRebuild();

  struct Row {
    ItemType type = TypeTab;
    QString title;
    int tabIndex = -1;
    quint64 paneId = 0;
    int paneCount = 0;
    bool isCurrentTab = false;
    QString pwd;
    QString colTag;
    bool isActive = false;
    bool hasAlert = false;
  };

  WorkspaceModel *m_workspace = nullptr;
  QList<Row> m_rows;
  int m_tabRowCount = 0;
  int m_laneRowCount = 0;
  bool m_active = true;
  bool m_dirty = false;
};

} // namespace khostty::model
