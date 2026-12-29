#pragma once

#include "model/worklane_model.h"

#include <QAbstractListModel>
#include <QList>
#include <QString>

namespace khostty {
class KhosttyConfig;
}

namespace khostty::model {

/**
 * Top-level tab model owning every WorklaneModel (which in turn owns every
 * std::shared_ptr<TerminalSession>).
 */
class WorkspaceModel : public QAbstractListModel {
  Q_OBJECT

  Q_PROPERTY(int count READ count NOTIFY countChanged)
  Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY
                 currentIndexChanged)
  Q_PROPERTY(WorklaneModel *currentWorklane READ currentWorklane NOTIFY
                 currentIndexChanged)
  Q_PROPERTY(quint64 activePaneId READ activePaneId NOTIFY activePaneChanged)
  Q_PROPERTY(bool multiTabEnabled READ multiTabEnabled NOTIFY
                 multiTabEnabledChanged)

public:
  enum Roles {
    TabIndexRole = Qt::UserRole + 1,
    TitleRole,
    DisplayTitleRole,
    PaneCountRole,
    ColumnCountRole,
    IsCurrentRole,
    HasAlertRole,
    SessionDomainRole,
    WorklaneRole,
  };
  Q_ENUM(Roles)

  explicit WorkspaceModel(QObject *parent = nullptr,
                          SessionFactory factory = {});
  ~WorkspaceModel() override = default;

  // QAbstractListModel
  int rowCount(const QModelIndex &parent = QModelIndex()) const override;
  QVariant data(const QModelIndex &index,
                int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;

  void setSessionFactory(SessionFactory factory);
  void setConfig(KhosttyConfig *config);

  [[nodiscard]] int count() const { return static_cast<int>(m_tabs.size()); }
  [[nodiscard]] int currentIndex() const { return m_currentIndex; }
  [[nodiscard]] WorklaneModel *currentWorklane() const;
  Q_INVOKABLE WorklaneModel *worklaneAt(int index) const;
  [[nodiscard]] quint64 activePaneId() const;
  [[nodiscard]] bool multiTabEnabled() const { return m_tabs.size() > 1; }
  Q_INVOKABLE QString tabDisplayTitle(int index) const;
  Q_INVOKABLE int tabIndexForPane(quint64 paneId) const;
  Q_INVOKABLE bool canMovePane(quint64 paneId, int targetTabIndex) const;

  Q_INVOKABLE WorklaneModel *createTab(const QString &title = QString(),
                                       const QString &initialDir = QString(),
                                       const QString &sessionDomain =
                                           QStringLiteral("local"));
  WorklaneModel *createTab(const QString &title, const QString &initialDir,
                           const QString &sessionDomain,
                           std::shared_ptr<TerminalSession> initialSession);
  Q_INVOKABLE WorklaneModel *newTab();
  Q_INVOKABLE bool closeTab(int index);
  Q_INVOKABLE bool closeCurrentTab();

  Q_INVOKABLE void setCurrentIndex(int index);
  Q_INVOKABLE void nextTab();
  Q_INVOKABLE void prevTab();
  Q_INVOKABLE void gotoTab(int oneBasedIndex);
  Q_INVOKABLE void gotoLastTab();

  Q_INVOKABLE bool moveTab(int fromIndex, int toIndex);
  Q_INVOKABLE bool movePane(quint64 paneId, int targetTabIndex,
                            quint64 targetPaneId = 0, bool insertAfter = true,
                            bool stackUnder = false);

signals:
  void countChanged(int count);
  void currentIndexChanged(int index);
  void multiTabEnabledChanged(bool enabled);
  void activePaneChanged(quint64 paneId);
  void titleChanged(const QString &title);
  void workspaceChanged();
  void empty();

private:
  struct TabEntry {
    WorklaneModel *worklane = nullptr;
    QString customTitle;
  };

  void wireWorklane(WorklaneModel *wl);
  void emitTabChanged(int index);
  void notifyMultiTabIfChanged(bool wasMulti);

  QList<TabEntry> m_tabs;
  int m_currentIndex = -1;
  bool m_wasMultiTab = false;
  SessionFactory m_sessionFactory;
  KhosttyConfig *m_config = nullptr;
};

} // namespace khostty::model
