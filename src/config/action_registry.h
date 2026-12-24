#pragma once

#include <KSharedConfig>
#include <QAbstractListModel>
#include <QHash>
#include <QKeySequence>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace khostty {

struct ActionEntry {
  QString id;
  QString title;
  QString category;
  QString iconName;
  QList<QKeySequence> defaultShortcuts;
  QList<QKeySequence> shortcuts;
  bool checkable = false;
  bool checked = false;
  bool enabled = true;
  bool showInPalette = true;
  bool showInMenu = true;
};

class ActionRegistry : public QAbstractListModel {
  Q_OBJECT
  Q_PROPERTY(bool multiTabEnabled READ multiTabEnabled WRITE setMultiTabEnabled
                 NOTIFY multiTabEnabledChanged)

public:
  enum Roles {
    IdRole = Qt::UserRole + 1,
    TitleRole,
    CategoryRole,
    IconNameRole,
    ShortcutTextRole,
    ShortcutsRole,
    CheckableRole,
    CheckedRole,
    EnabledRole,
    ShowInPaletteRole,
    ShowInMenuRole,
  };
  Q_ENUM(Roles)

  explicit ActionRegistry(QObject *parent = nullptr);
  explicit ActionRegistry(KSharedConfig::Ptr config, QObject *parent = nullptr);
  ~ActionRegistry() override = default;

  // QAbstractListModel interface
  int rowCount(const QModelIndex &parent = QModelIndex()) const override;
  QVariant data(const QModelIndex &index,
                int role = Qt::DisplayRole) const override;
  QHash<int, QByteArray> roleNames() const override;

  // Lookup & state
  const ActionEntry *action(const QString &id) const;
  QStringList allActionIds() const;
  Q_INVOKABLE QString shortcutText(const QString &id) const;
  Q_INVOKABLE QStringList shortcutsForAction(const QString &id) const;
  Q_INVOKABLE bool isEnabled(const QString &id) const;
  Q_INVOKABLE void setEnabled(const QString &id, bool enabled);
  Q_INVOKABLE bool isChecked(const QString &id) const;
  Q_INVOKABLE void setChecked(const QString &id, bool checked);

  bool multiTabEnabled() const { return m_multiTabEnabled; }
  Q_INVOKABLE void setMultiTabEnabled(bool enabled);

  // Shortcut ownership & persistence ([Shortcuts] in khosttyrc)
  Q_INVOKABLE void loadShortcuts();
  Q_INVOKABLE void saveShortcuts();
  Q_INVOKABLE void setShortcuts(const QString &id,
                                const QList<QKeySequence> &shortcuts);
  Q_INVOKABLE void setShortcutStrings(const QString &id,
                                      const QStringList &shortcuts);
  Q_INVOKABLE void resetShortcut(const QString &id);
  Q_INVOKABLE void resetAllShortcuts();

  // Single-owner key matching (for TerminalItem::event(QEvent::ShortcutOverride))
  Q_INVOKABLE QString matchesKeyEvent(int key,
                                      Qt::KeyboardModifiers mods) const;

  // Execution
  Q_INVOKABLE bool triggerAction(const QString &id);

  // Menus & Command Palette (Ctrl+Shift+P)
  Q_INVOKABLE QVariantList actionsForCategory(const QString &category) const;
  Q_INVOKABLE QVariantList filterActions(const QString &query) const;
  Q_INVOKABLE static int fuzzyScore(const QString &query, const QString &text);

  // Diagnostics / test helpers
  Q_INVOKABLE bool hasAmbiguousShortcuts() const;
  Q_INVOKABLE QStringList ambiguousShortcuts() const;

signals:
  void actionTriggered(const QString &id);
  void shortcutsChanged();
  void multiTabEnabledChanged(bool enabled);

private:
  void registerDefaultActions();
  void addAction(ActionEntry entry);
  int indexOfAction(const QString &id) const;
  QVariantMap entryToVariantMap(const ActionEntry &entry) const;
  static QKeySequence normalizeCombination(int key, Qt::KeyboardModifiers mods);

  KSharedConfig::Ptr m_config;
  QList<ActionEntry> m_actions;
  QHash<QString, int> m_indexById;
  bool m_multiTabEnabled = false;
};

} // namespace khostty
