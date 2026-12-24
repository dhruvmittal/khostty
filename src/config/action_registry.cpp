#include "config/action_registry.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <kconfig_version.h>
#include <QKeyCombination>
#include <algorithm>

namespace khostty {

namespace {
constexpr const char *kConfigFileName = "khosttyrc";
constexpr const char *kGroupShortcuts = "Shortcuts";
constexpr const char *kNoneSentinel = "none";

constexpr Qt::KeyboardModifiers kRelevantModifiers =
    Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier |
    Qt::MetaModifier;

QString joinPortable(const QList<QKeySequence> &seqs) {
  QStringList parts;
  parts.reserve(seqs.size());
  for (const QKeySequence &seq : seqs) {
    if (!seq.isEmpty()) {
      parts.append(seq.toString(QKeySequence::PortableText));
    }
  }
  return parts.join(QLatin1Char(';'));
}

QList<QKeySequence> parsePortable(const QString &raw) {
  const QString trimmed = raw.trimmed();
  if (trimmed.isEmpty() ||
      trimmed.compare(QLatin1String(kNoneSentinel), Qt::CaseInsensitive) == 0) {
    return {};
  }
  QList<QKeySequence> result;
  const QStringList parts = trimmed.split(QLatin1Char(';'), Qt::SkipEmptyParts);
  for (const QString &part : parts) {
    const QKeySequence seq =
        QKeySequence::fromString(part.trimmed(), QKeySequence::PortableText);
    if (!seq.isEmpty()) {
      result.append(seq);
    }
  }
  return result;
}

bool isWordBoundary(QChar ch) {
  return ch.isSpace() || ch == QLatin1Char('-') || ch == QLatin1Char('_') ||
         ch == QLatin1Char('/');
}

bool shortcutListsEqual(const QList<QKeySequence> &a,
                        const QList<QKeySequence> &b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (int i = 0; i < a.size(); ++i) {
    if (a[i].toString(QKeySequence::PortableText) !=
        b[i].toString(QKeySequence::PortableText)) {
      return false;
    }
  }
  return true;
}

bool isMultiTabActionId(const QString &id) {
  return id.startsWith(QLatin1String("goto_tab_"));
}
} // namespace

ActionRegistry::ActionRegistry(QObject *parent)
    : ActionRegistry(KSharedConfig::openConfig(QLatin1String(kConfigFileName)),
                     parent) {}

ActionRegistry::ActionRegistry(KSharedConfig::Ptr config, QObject *parent)
    : QAbstractListModel(parent),
      m_config(config ? std::move(config)
                      : KSharedConfig::openConfig(QLatin1String(kConfigFileName))) {
  registerDefaultActions();
  loadShortcuts();
}

void ActionRegistry::addAction(ActionEntry entry) {
  if (entry.shortcuts.isEmpty() && !entry.defaultShortcuts.isEmpty()) {
    entry.shortcuts = entry.defaultShortcuts;
  }
  m_indexById.insert(entry.id, m_actions.size());
  m_actions.append(std::move(entry));
}

void ActionRegistry::registerDefaultActions() {
  // All titles intentionally contain ZERO '&' mnemonics to avoid Alt hijacking
  // in readline, vim, tmux, and other terminal applications.

  // File
  addAction({QStringLiteral("new_tab"),
             i18n("New Tab"),
             QStringLiteral("File"),
             QStringLiteral("tab-new"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("new_window"),
             i18n("New Window"),
             QStringLiteral("File"),
             QStringLiteral("window-new"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("close_active"),
             i18n("Close Active Terminal"),
             QStringLiteral("File"),
             QStringLiteral("tab-close"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("close_tab"),
             i18n("Close Tab"),
             QStringLiteral("File"),
             QStringLiteral("tab-close-other"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::ALT | Qt::Key_W)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("close_window"),
             i18n("Close Window"),
             QStringLiteral("File"),
             QStringLiteral("window-close"),
             {QKeySequence(Qt::ALT | Qt::Key_F4)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("file_quit"),
             i18n("Quit"),
             QStringLiteral("File"),
             QStringLiteral("application-exit"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Q)},
             {},
             false,
             false,
             true,
             true,
             true});

  // Edit
  addAction({QStringLiteral("edit_copy"),
             i18n("Copy"),
             QStringLiteral("Edit"),
             QStringLiteral("edit-copy"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("edit_paste"),
             i18n("Paste"),
             QStringLiteral("Edit"),
             QStringLiteral("edit-paste"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("edit_find"),
             i18n("Find"),
             QStringLiteral("Edit"),
             QStringLiteral("edit-find"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F)},
             {},
             false,
             false,
             true,
             true,
             true});

  // View
  addAction({QStringLiteral("open_kcommand_bar"),
             i18n("Command Palette"),
             QStringLiteral("View"),
             QStringLiteral("system-search"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P),
              QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_I)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("toggle_sidebar"),
             i18n("Toggle Worklane Sidebar"),
             QStringLiteral("View"),
             QStringLiteral("sidebar-show"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B)},
             {},
             true,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("next_tab"),
             i18n("Next Tab"),
             QStringLiteral("View"),
             QStringLiteral("go-next"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Right),
              QKeySequence(Qt::CTRL | Qt::Key_PageDown)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("prev_tab"),
             i18n("Previous Tab"),
             QStringLiteral("View"),
             QStringLiteral("go-previous"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Left),
              QKeySequence(Qt::CTRL | Qt::Key_PageUp)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("clear_scrollback"),
             i18n("Clear Scrollback"),
             QStringLiteral("View"),
             QStringLiteral("edit-clear-history"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_K)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("view_zoom_in"),
             i18n("Zoom In"),
             QStringLiteral("View"),
             QStringLiteral("zoom-in"),
             {QKeySequence(Qt::CTRL | Qt::Key_Plus),
              QKeySequence(Qt::CTRL | Qt::Key_Equal)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("view_zoom_out"),
             i18n("Zoom Out"),
             QStringLiteral("View"),
             QStringLiteral("zoom-out"),
             {QKeySequence(Qt::CTRL | Qt::Key_Minus)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("view_zoom_reset"),
             i18n("Reset Zoom"),
             QStringLiteral("View"),
             QStringLiteral("zoom-original"),
             {QKeySequence(Qt::CTRL | Qt::Key_0)},
             {},
             false,
             false,
             true,
             true,
             true});

  // Tab direct selection (Alt+1..8, Alt+9 last) — gated on multiTabEnabled
  for (int i = 1; i <= 8; ++i) {
    addAction({QStringLiteral("goto_tab_%1").arg(i),
               i18n("Go to Tab %1", i),
               QStringLiteral("View"),
               QStringLiteral("go-jump"),
               {QKeySequence(Qt::ALT | (Qt::Key_0 + i))},
               {},
               false,
               false,
               m_multiTabEnabled,
               true,
               false});
  }
  addAction({QStringLiteral("goto_tab_last"),
             i18n("Go to Last Tab"),
             QStringLiteral("View"),
             QStringLiteral("go-last"),
             {QKeySequence(Qt::ALT | Qt::Key_9)},
             {},
             false,
             false,
             m_multiTabEnabled,
             true,
             false});

  // Worklanes
  addAction({QStringLiteral("new_split_right"),
             i18n("Split Right"),
             QStringLiteral("Worklanes"),
             QStringLiteral("view-split-left-right"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("new_split_down"),
             i18n("Split Down"),
             QStringLiteral("Worklanes"),
             QStringLiteral("view-split-top-bottom"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("focus_prev_column"),
             i18n("Focus Left Split"),
             QStringLiteral("Worklanes"),
             QStringLiteral("go-previous"),
             {QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Left)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("focus_next_column"),
             i18n("Focus Right Split"),
             QStringLiteral("Worklanes"),
             QStringLiteral("go-next"),
             {QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Right)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("focus_up"),
             i18n("Focus Up Split"),
             QStringLiteral("Worklanes"),
             QStringLiteral("go-up"),
             {QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Up)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("focus_down"),
             i18n("Focus Down Split"),
             QStringLiteral("Worklanes"),
             QStringLiteral("go-down"),
             {QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Down)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("toggle_split_zoom"),
             i18n("Toggle Split Zoom"),
             QStringLiteral("Worklanes"),
             QStringLiteral("view-fullscreen"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Return)},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("equalize_splits"),
             i18n("Equalize Splits"),
             QStringLiteral("Worklanes"),
             QStringLiteral("view-grid"),
             {QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Equal)},
             {},
             false,
             false,
             true,
             true,
             true});

  // Settings
  addAction({QStringLiteral("options_show_menubar"),
             i18n("Show Menu Bar"),
             QStringLiteral("Settings"),
             QStringLiteral("show-menu"),
             {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_M)},
             {},
             true,
             true, // defaults visible when Global Menu is not active
             true,
             true,
             true});
  addAction({QStringLiteral("options_configure_keybinding"),
             i18n("Configure Keyboard Shortcuts"),
             QStringLiteral("Settings"),
             QStringLiteral("configure-shortcuts"),
             {},
             {},
             false,
             false,
             true,
             true,
             true});
  addAction({QStringLiteral("options_configure"),
             i18n("Configure Khostty"),
             QStringLiteral("Settings"),
             QStringLiteral("configure"),
             {QKeySequence(Qt::CTRL | Qt::Key_Comma)},
             {},
             false,
             false,
             true,
             true,
             true});
}

int ActionRegistry::rowCount(const QModelIndex &parent) const {
  return parent.isValid() ? 0 : static_cast<int>(m_actions.size());
}

QVariant ActionRegistry::data(const QModelIndex &index, int role) const {
  if (!index.isValid() || index.row() < 0 || index.row() >= m_actions.size()) {
    return {};
  }
  const ActionEntry &e = m_actions[index.row()];
  switch (role) {
  case Qt::DisplayRole:
  case TitleRole:
    return e.title;
  case IdRole:
    return e.id;
  case CategoryRole:
    return e.category;
  case IconNameRole:
    return e.iconName;
  case ShortcutTextRole:
    return e.shortcuts.isEmpty()
               ? QString()
               : e.shortcuts.first().toString(QKeySequence::NativeText);
  case ShortcutsRole: {
    QStringList list;
    list.reserve(e.shortcuts.size());
    for (const QKeySequence &seq : e.shortcuts) {
      list.append(seq.toString(QKeySequence::PortableText));
    }
    return list;
  }
  case CheckableRole:
    return e.checkable;
  case CheckedRole:
    return e.checked;
  case EnabledRole:
    return e.enabled;
  case ShowInPaletteRole:
    return e.showInPalette;
  case ShowInMenuRole:
    return e.showInMenu;
  default:
    return {};
  }
}

QHash<int, QByteArray> ActionRegistry::roleNames() const {
  return {
      {IdRole, QByteArrayLiteral("actionId")},
      {TitleRole, QByteArrayLiteral("title")},
      {CategoryRole, QByteArrayLiteral("category")},
      {IconNameRole, QByteArrayLiteral("iconName")},
      {ShortcutTextRole, QByteArrayLiteral("shortcutText")},
      {ShortcutsRole, QByteArrayLiteral("shortcuts")},
      {CheckableRole, QByteArrayLiteral("checkable")},
      {CheckedRole, QByteArrayLiteral("checked")},
      {EnabledRole, QByteArrayLiteral("enabled")},
      {ShowInPaletteRole, QByteArrayLiteral("showInPalette")},
      {ShowInMenuRole, QByteArrayLiteral("showInMenu")},
  };
}

int ActionRegistry::indexOfAction(const QString &id) const {
  return m_indexById.value(id, -1);
}

const ActionEntry *ActionRegistry::action(const QString &id) const {
  const int idx = indexOfAction(id);
  return idx >= 0 ? &m_actions[idx] : nullptr;
}

QStringList ActionRegistry::allActionIds() const {
  QStringList ids;
  ids.reserve(m_actions.size());
  for (const ActionEntry &e : m_actions) {
    ids.append(e.id);
  }
  return ids;
}

QString ActionRegistry::shortcutText(const QString &id) const {
  const ActionEntry *e = action(id);
  if (!e || e->shortcuts.isEmpty()) {
    return {};
  }
  return e->shortcuts.first().toString(QKeySequence::NativeText);
}

QStringList ActionRegistry::shortcutsForAction(const QString &id) const {
  const ActionEntry *e = action(id);
  if (!e) {
    return {};
  }
  QStringList out;
  out.reserve(e->shortcuts.size());
  for (const QKeySequence &seq : e->shortcuts) {
    out.append(seq.toString(QKeySequence::PortableText));
  }
  return out;
}

bool ActionRegistry::isEnabled(const QString &id) const {
  const ActionEntry *e = action(id);
  return e ? e->enabled : false;
}

void ActionRegistry::setEnabled(const QString &id, bool enabled) {
  const int idx = indexOfAction(id);
  if (idx < 0 || m_actions[idx].enabled == enabled) {
    return;
  }
  m_actions[idx].enabled = enabled;
  const QModelIndex mi = index(idx, 0);
  emit dataChanged(mi, mi, {EnabledRole});
}

bool ActionRegistry::isChecked(const QString &id) const {
  const ActionEntry *e = action(id);
  return e ? e->checked : false;
}

void ActionRegistry::setChecked(const QString &id, bool checked) {
  const int idx = indexOfAction(id);
  if (idx < 0 || !m_actions[idx].checkable ||
      m_actions[idx].checked == checked) {
    return;
  }
  m_actions[idx].checked = checked;
  const QModelIndex mi = index(idx, 0);
  emit dataChanged(mi, mi, {CheckedRole});
}

void ActionRegistry::setMultiTabEnabled(bool enabled) {
  if (m_multiTabEnabled == enabled) {
    return;
  }
  m_multiTabEnabled = enabled;
  for (int i = 0; i < m_actions.size(); ++i) {
    if (isMultiTabActionId(m_actions[i].id) &&
        m_actions[i].enabled != enabled) {
      m_actions[i].enabled = enabled;
      const QModelIndex mi = index(i, 0);
      emit dataChanged(mi, mi, {EnabledRole});
    }
  }
  emit multiTabEnabledChanged(m_multiTabEnabled);
}

void ActionRegistry::loadShortcuts() {
  if (!m_config) {
    return;
  }
  m_config->reparseConfiguration();
  const KConfigGroup grp(m_config, QLatin1String(kGroupShortcuts));

  bool anyChanged = false;
  for (int i = 0; i < m_actions.size(); ++i) {
    ActionEntry &e = m_actions[i];
    const QList<QKeySequence> target =
        grp.hasKey(e.id) ? parsePortable(grp.readEntry(e.id, QString()))
                         : e.defaultShortcuts;
    if (!shortcutListsEqual(e.shortcuts, target)) {
      e.shortcuts = target;
      const QModelIndex mi = index(i, 0);
      emit dataChanged(mi, mi, {ShortcutTextRole, ShortcutsRole});
      anyChanged = true;
    }
  }
  if (anyChanged) {
    emit shortcutsChanged();
  }
}

void ActionRegistry::saveShortcuts() {
  if (!m_config) {
    return;
  }
  KConfigGroup grp(m_config, QLatin1String(kGroupShortcuts));
  for (const ActionEntry &e : m_actions) {
    if (shortcutListsEqual(e.shortcuts, e.defaultShortcuts)) {
      grp.deleteEntry(e.id);
    } else if (e.shortcuts.isEmpty()) {
      grp.writeEntry(e.id, QString::fromLatin1(kNoneSentinel));
    } else {
      grp.writeEntry(e.id, joinPortable(e.shortcuts));
    }
  }
#if KCONFIG_VERSION >= QT_VERSION_CHECK(6, 33, 0)
  m_config->syncNow();
#else
  m_config->sync();
#endif
}

void ActionRegistry::setShortcuts(const QString &id,
                                  const QList<QKeySequence> &shortcuts) {
  const int idx = indexOfAction(id);
  if (idx < 0 || shortcutListsEqual(m_actions[idx].shortcuts, shortcuts)) {
    return;
  }
  m_actions[idx].shortcuts = shortcuts;
  const QModelIndex mi = index(idx, 0);
  emit dataChanged(mi, mi, {ShortcutTextRole, ShortcutsRole});
  emit shortcutsChanged();
}

void ActionRegistry::setShortcutStrings(const QString &id,
                                        const QStringList &shortcuts) {
  QList<QKeySequence> parsed;
  parsed.reserve(shortcuts.size());
  for (const QString &s : shortcuts) {
    const QKeySequence seq =
        QKeySequence::fromString(s.trimmed(), QKeySequence::PortableText);
    if (!seq.isEmpty()) {
      parsed.append(seq);
    }
  }
  setShortcuts(id, parsed);
}

void ActionRegistry::resetShortcut(const QString &id) {
  const int idx = indexOfAction(id);
  if (idx < 0) {
    return;
  }
  setShortcuts(id, m_actions[idx].defaultShortcuts);
}

void ActionRegistry::resetAllShortcuts() {
  bool anyChanged = false;
  for (int i = 0; i < m_actions.size(); ++i) {
    if (!shortcutListsEqual(m_actions[i].shortcuts,
                            m_actions[i].defaultShortcuts)) {
      m_actions[i].shortcuts = m_actions[i].defaultShortcuts;
      const QModelIndex mi = index(i, 0);
      emit dataChanged(mi, mi, {ShortcutTextRole, ShortcutsRole});
      anyChanged = true;
    }
  }
  if (anyChanged) {
    emit shortcutsChanged();
  }
}

QKeySequence ActionRegistry::normalizeCombination(int key,
                                                  Qt::KeyboardModifiers mods) {
  Qt::KeyboardModifiers cleanMods = mods & kRelevantModifiers;
  int cleanKey = key;
  if (cleanKey == Qt::Key_Enter) {
    cleanKey = Qt::Key_Return;
  } else if (cleanKey == Qt::Key_Backtab) {
    cleanKey = Qt::Key_Tab;
    cleanMods |= Qt::ShiftModifier;
  }
  return QKeySequence(QKeyCombination(cleanMods, static_cast<Qt::Key>(cleanKey)));
}

QString ActionRegistry::matchesKeyEvent(int key,
                                        Qt::KeyboardModifiers mods) const {
  if (key == 0 || key == Qt::Key_unknown) {
    return {};
  }
  const QKeySequence candidate = normalizeCombination(key, mods);
  for (const ActionEntry &e : m_actions) {
    if (!e.enabled) {
      continue;
    }
    for (const QKeySequence &seq : e.shortcuts) {
      if (seq.matches(candidate) == QKeySequence::ExactMatch) {
        return e.id;
      }
    }
  }

  // On US keyboards, Ctrl+Shift+= delivers Key_Plus with ShiftModifier.
  // Match Ctrl++ when the only extra modifier is Shift.
  if (key == Qt::Key_Plus && (mods & Qt::ShiftModifier)) {
    const QKeySequence unshifted =
        normalizeCombination(key, mods & ~Qt::ShiftModifier);
    for (const ActionEntry &e : m_actions) {
      if (!e.enabled) {
        continue;
      }
      for (const QKeySequence &seq : e.shortcuts) {
        if (seq.matches(unshifted) == QKeySequence::ExactMatch) {
          return e.id;
        }
      }
    }
  }
  return {};
}

bool ActionRegistry::triggerAction(const QString &id) {
  const int idx = indexOfAction(id);
  if (idx < 0 || !m_actions[idx].enabled) {
    return false;
  }
  if (m_actions[idx].checkable) {
    m_actions[idx].checked = !m_actions[idx].checked;
    const QModelIndex mi = index(idx, 0);
    emit dataChanged(mi, mi, {CheckedRole});
  }
  emit actionTriggered(id);
  return true;
}

QVariantMap ActionRegistry::entryToVariantMap(const ActionEntry &e) const {
  QStringList seqStrings;
  seqStrings.reserve(e.shortcuts.size());
  for (const QKeySequence &seq : e.shortcuts) {
    seqStrings.append(seq.toString(QKeySequence::PortableText));
  }
  return {
      {QStringLiteral("id"), e.id},
      {QStringLiteral("title"), e.title},
      {QStringLiteral("category"), e.category},
      {QStringLiteral("iconName"), e.iconName},
      {QStringLiteral("shortcutText"),
       e.shortcuts.isEmpty()
           ? QString()
           : e.shortcuts.first().toString(QKeySequence::NativeText)},
      {QStringLiteral("shortcuts"), seqStrings},
      {QStringLiteral("checkable"), e.checkable},
      {QStringLiteral("checked"), e.checked},
      {QStringLiteral("enabled"), e.enabled},
  };
}

QVariantList ActionRegistry::actionsForCategory(const QString &category) const {
  QVariantList out;
  for (const ActionEntry &e : m_actions) {
    if (e.showInMenu &&
        e.category.compare(category, Qt::CaseInsensitive) == 0) {
      out.append(entryToVariantMap(e));
    }
  }
  return out;
}

int ActionRegistry::fuzzyScore(const QString &query, const QString &text) {
  const QString q = query.trimmed().toLower();
  if (q.isEmpty()) {
    return 0;
  }
  const QString t = text.toLower();
  int qi = 0;
  int score = 0;
  int consecutive = 0;
  int lastMatch = -1;

  for (int ti = 0; ti < t.size() && qi < q.size(); ++ti) {
    if (t[ti] == q[qi]) {
      score += 10;
      if (ti == 0) {
        score += 20;
      } else if (isWordBoundary(t[ti - 1])) {
        score += 15;
      }
      if (lastMatch == ti - 1) {
        ++consecutive;
        score += 10 * consecutive;
      } else {
        consecutive = 0;
      }
      lastMatch = ti;
      ++qi;
    }
  }
  if (qi < q.size()) {
    return -1;
  }
  // Prefer shorter, tighter matches.
  score -= static_cast<int>(t.size() - q.size());
  return std::max(1, score);
}

QVariantList ActionRegistry::filterActions(const QString &query) const {
  struct Ranked {
    int score;
    int order;
    QVariantMap data;
  };
  QList<Ranked> ranked;
  const bool emptyQuery = query.trimmed().isEmpty();

  for (int i = 0; i < m_actions.size(); ++i) {
    const ActionEntry &e = m_actions[i];
    if (!e.showInPalette || !e.enabled) {
      continue;
    }
    int best = 0;
    if (!emptyQuery) {
      const int titleScore = fuzzyScore(query, e.title);
      const int catTitleScore =
          fuzzyScore(query, e.category + QLatin1Char(' ') + e.title);
      const int idScore = fuzzyScore(query, e.id);
      best = std::max({titleScore, catTitleScore, idScore});
      if (best < 0) {
        continue;
      }
    }
    QVariantMap map = entryToVariantMap(e);
    map.insert(QStringLiteral("score"), best);
    ranked.append({best, i, std::move(map)});
  }

  std::sort(ranked.begin(), ranked.end(),
            [](const Ranked &a, const Ranked &b) {
              if (a.score != b.score) {
                return a.score > b.score;
              }
              return a.order < b.order;
            });

  QVariantList out;
  out.reserve(ranked.size());
  for (Ranked &r : ranked) {
    out.append(std::move(r.data));
  }
  return out;
}

QStringList ActionRegistry::ambiguousShortcuts() const {
  QHash<QString, QStringList> owners;
  for (const ActionEntry &e : m_actions) {
    for (const QKeySequence &seq : e.shortcuts) {
      if (seq.isEmpty()) {
        continue;
      }
      const QString key = seq.toString(QKeySequence::PortableText);
      owners[key].append(e.id);
    }
  }
  QStringList conflicts;
  for (auto it = owners.constBegin(); it != owners.constEnd(); ++it) {
    if (it.value().size() > 1) {
      conflicts.append(
          QStringLiteral("%1 -> %2").arg(it.key(), it.value().join(QStringLiteral(", "))));
    }
  }
  conflicts.sort();
  return conflicts;
}

bool ActionRegistry::hasAmbiguousShortcuts() const {
  return !ambiguousShortcuts().isEmpty();
}

} // namespace khostty
