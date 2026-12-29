#include <QCoreApplication>
#include <QDir>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QtTest>

#include "model/sidebar_model.h"
#include "model/worklane_model.h"
#include "model/workspace_model.h"
#include "vt/terminal_session.h"

using khostty::model::DetachedPane;
using khostty::model::SidebarModel;
using khostty::model::WorklaneModel;
using khostty::model::WorkspaceModel;
using khostty::vt::TerminalSession;

namespace {
// Creates a headless TerminalSession with null transport (no PTY/shell spawned).
std::shared_ptr<TerminalSession> makeStubSession(const QString &) {
  return TerminalSession::create(nullptr, 80, 24, 9, 18);
}
} // namespace

class TestWorklaneModel : public QObject {
  Q_OBJECT

private slots:
  void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

  void testFormatPositionTag() {
    QCOMPARE(WorklaneModel::formatPositionTag(0, 1, 0, 1), QString());
    QCOMPARE(WorklaneModel::formatPositionTag(0, 2, 0, 1),
             QStringLiteral("Col 1/2"));
    QCOMPARE(WorklaneModel::formatPositionTag(0, 1, 1, 3),
             QStringLiteral("Split 2/3"));
    QCOMPARE(WorklaneModel::formatPositionTag(1, 3, 0, 2),
             QStringLiteral("Col 2/3 · 1/2"));
  }

  void testSplitZoomAndClose() {
    WorklaneModel wl(nullptr, QString(), makeStubSession);
    wl.setViewportSize(800, 600);

    QCOMPARE(wl.columnCount(), 1);
    QCOMPARE(wl.paneCount(), 1);
    QVERIFY(!wl.hasAnySplit());
    QVERIFY(wl.showHeader(false));
    QVERIFY(!wl.showHeader(true));

    const quint64 first = wl.activePaneId();
    QVERIFY(first != 0);
    QVERIFY(wl.sessionForPane(first) != nullptr);

    const quint64 second = wl.splitVertical(first);
    QVERIFY(second != 0);

    QCOMPARE(wl.columnCount(), 1);
    QCOMPARE(wl.rowCountInColumn(0), 2);
    QCOMPARE(wl.paneCount(), 2);
    QVERIFY(wl.hasAnySplit());
    QVERIFY(wl.showHeader(true));

    wl.setActivePane(first);
    wl.toggleSplitZoom();

    QVERIFY(wl.isPaneZoomed(first));
    QVERIFY(!wl.isPaneHidden(first));
    QVERIFY(wl.isPaneHidden(second));
    QCOMPARE(wl.rowHeight(0, 0), 600);
    QCOMPARE(wl.rowHeight(0, 1), 0);

    // Closing the zoomed pane must unzoom and unhide the remaining sibling.
    QVERIFY(wl.closePane(first));

    QCOMPARE(wl.columnCount(), 1);
    QCOMPARE(wl.paneCount(), 1);
    QVERIFY(!wl.hasAnySplit());
    QVERIFY(!wl.isPaneHidden(second));
    QVERIFY(!wl.isPaneZoomed(second));
    QCOMPARE(wl.zoomedPaneId(), quint64(0));
    QCOMPARE(wl.separatorX(0), -1);
  }

  void testCrossColumnZoom() {
    WorklaneModel wl(nullptr, QString(), makeStubSession);
    wl.setViewportSize(1000, 600);

    const quint64 col1Top = wl.activePaneId();
    const quint64 col1Bot = wl.splitVertical(col1Top);
    const quint64 col2 = wl.addColumn();
    QVERIFY(col1Top != 0 && col1Bot != 0 && col2 != 0);

    wl.setActivePane(col1Top);
    wl.toggleSplitZoom();
    QVERIFY(wl.isPaneHidden(col1Bot));

    // Switching focus to a single-pane column and toggling zoom must unzoom Col 1.
    wl.setActivePane(col2);
    wl.toggleSplitZoom();
    QVERIFY(!wl.isPaneHidden(col1Bot));
    QCOMPARE(wl.zoomedPaneId(), quint64(0));
  }

  void testDetachAndReattach() {
    WorklaneModel wl(nullptr, QString(), makeStubSession);
    wl.setViewportSize(800, 600);

    const quint64 s1 = wl.activePaneId();
    const quint64 s2 = wl.splitVertical(s1);
    QCOMPARE(wl.columnCount(), 1);
    QCOMPARE(wl.paneCount(), 2);

    const std::shared_ptr<TerminalSession> originalSession =
        wl.sessionForPane(s2);
    QVERIFY(originalSession != nullptr);

    DetachedPane detached = wl.detachPane(s2);
    QVERIFY(detached.isValid());
    QCOMPARE(detached.session.get(), originalSession.get());
    QCOMPARE(wl.columnCount(), 1);
    QCOMPARE(wl.paneCount(), 1);
    QVERIFY(!wl.hasAnySplit());

    wl.attachPaneAsColumn(std::move(detached), 1);
    QCOMPARE(wl.columnCount(), 2);
    QCOMPARE(wl.paneCount(), 2);
    QVERIFY(wl.hasAnySplit());
    QCOMPARE(wl.columnIndexOf(s2), 1);
    // Session ownership preserved intact across detach/reattach.
    QCOMPARE(wl.sessionForPane(s2).get(), originalSession.get());
  }

  void testSingleColumnVerticalSplitsResize() {
    WorklaneModel wl(nullptr, QString(), makeStubSession);
    wl.setViewportSize(900, 600);

    const quint64 s1 = wl.activePaneId();
    QVERIFY(s1 != 0);
    QVERIFY(wl.splitVertical(s1) != 0);
    QVERIFY(wl.splitVertical(s1) != 0);

    QCOMPARE(wl.columnCount(), 1);
    QCOMPARE(wl.rowCountInColumn(0), 3);
    QVERIFY(wl.hasAnySplit());
    QCOMPARE(wl.separatorX(0), -1);

    QCOMPARE(wl.columnX(0), 0);
    QCOMPARE(wl.columnWidth(0), 900);
    QCOMPARE(wl.canvasWidth(), 900);
    QCOMPARE(wl.rowHeight(0, 0) + wl.rowHeight(0, 1) + wl.rowHeight(0, 2), 600);

    wl.setViewportSize(400, 600);
    QCOMPARE(wl.columnX(0), 0);
    QCOMPARE(wl.columnWidth(0), 400);

    wl.setViewportSize(1200, 600);
    QCOMPARE(wl.columnX(0), 0);
    QCOMPARE(wl.columnWidth(0), 1200);
    QCOMPARE(wl.canvasWidth(), 1200);

    wl.setSplitHeightRatio(0, 0, 0.5);
    QCOMPARE(wl.rowHeight(0, 0), 300);
  }

  void testMultiColumnResizeAndFlushLayout() {
    WorklaneModel wl(nullptr, QString(), makeStubSession);
    wl.setViewportSize(1000, 600);

    const quint64 s1 = wl.activePaneId();
    QVERIFY(s1 != 0);
    const quint64 s2 = wl.addColumn();
    QVERIFY(s2 != 0);

    QCOMPARE(wl.columnCount(), 2);
    QCOMPARE(wl.columnX(0), 0);
    QCOMPARE(wl.columnWidth(0), 492);
    QCOMPARE(wl.separatorX(0), 492);
    QCOMPARE(wl.columnX(1), 500);
    QCOMPARE(wl.columnWidth(1), 492);
    QCOMPARE(wl.separatorX(1), 992);
    QCOMPARE(wl.canvasWidth(), 1000);

    wl.setViewportSize(1001, 600);
    QCOMPARE(wl.columnWidth(0) + 8 + wl.columnWidth(1) + 8, 1001);
    QCOMPARE(wl.canvasWidth(), 1001);

    wl.setViewportSize(300, 600);
    QCOMPARE(wl.columnWidth(0), 270);
    QCOMPARE(wl.columnWidth(1), 270);
    QVERIFY(wl.columnWidth(0) <= 300);

    wl.setViewportSize(1400, 600);
    QCOMPARE(wl.columnWidth(0), 692);
    QCOMPARE(wl.columnWidth(1), 692);
    QCOMPARE(wl.canvasWidth(), 1400);

    wl.setColumnWidth(0, 320);
    QCOMPARE(wl.columnX(0), 0);
    QCOMPARE(wl.columnWidth(0), 320);
    QCOMPARE(wl.separatorX(0), 320);
    QCOMPARE(wl.columnX(1), 328);
    QCOMPARE(wl.separatorX(1), wl.columnX(1) + wl.columnWidth(1));

    // Equalize restores 50/50 ratios.
    wl.equalizeSplits();
    QCOMPARE(wl.columnWidth(0), 692);
    QCOMPARE(wl.columnWidth(1), 692);

    DetachedPane detached = wl.detachPane(s2);
    QVERIFY(detached.isValid());
    wl.attachPaneToColumn(std::move(detached), 0, 1);

    QCOMPARE(wl.columnCount(), 1);
    QCOMPARE(wl.rowCountInColumn(0), 2);
    QCOMPARE(wl.separatorX(0), -1);

    wl.setViewportSize(1200, 600);
    QCOMPARE(wl.columnX(0), 0);
    QCOMPARE(wl.columnWidth(0), 1200);
  }

  void testFocusNavigationAndScrollbar() {
    WorklaneModel wl(nullptr, QString(), makeStubSession);
    QVERIFY(!wl.showWorklaneScrollbar(true));

    const quint64 c0r0 = wl.activePaneId();
    const quint64 c0r1 = wl.splitVertical(c0r0);
    const quint64 c1r0 = wl.addColumn();
    QVERIFY(wl.showWorklaneScrollbar(true));
    QVERIFY(!wl.showWorklaneScrollbar(false));

    wl.setActivePane(c0r0);
    wl.focusDownSplit();
    QCOMPARE(wl.activePaneId(), c0r1);
    wl.focusUpSplit();
    QCOMPARE(wl.activePaneId(), c0r0);
    wl.focusRightColumn();
    QCOMPARE(wl.activePaneId(), c1r0);
    wl.focusLeftColumn();
    QCOMPARE(wl.activePaneId(), c0r0);
  }

  void testCrossTabMovePaneMoveTabAndDomainCheck() {
    WorkspaceModel ws(nullptr, makeStubSession);
    QSignalSpy multiSpy(&ws, &WorkspaceModel::multiTabEnabledChanged);

    WorklaneModel *tab0 = ws.createTab(QStringLiteral("Alpha"));
    QVERIFY(!ws.multiTabEnabled());
    WorklaneModel *tab1 = ws.createTab(QStringLiteral("Beta"));
    QVERIFY(ws.multiTabEnabled());
    QCOMPARE(multiSpy.count(), 1);

    const quint64 p0 = tab0->activePaneId();
    const quint64 p0Split = tab0->splitVertical(p0);
    tab0->setPaneTitle(p0Split, QStringLiteral("vim"));
    QCOMPARE(ws.tabDisplayTitle(0), QStringLiteral("vim · 2"));

    const quint64 p1 = tab1->activePaneId();
    QVERIFY(tab0->canAcceptPaneFrom(tab1));

    // Move p0Split from tab0 into tab1 stacked under p1.
    QVERIFY(ws.movePane(p0Split, 1, p1, true, true));
    QCOMPARE(tab0->paneCount(), 1);
    QCOMPARE(tab1->paneCount(), 2);
    QCOMPARE(tab1->rowCountInColumn(0), 2);
    QCOMPARE(tab1->paneIdAt(0, 1), p0Split);
    QCOMPARE(ws.currentIndex(), 1);

    // No-op move (already immediately below p1) must return false.
    QVERIFY(!ws.movePane(p0Split, 1, p1, true, true));

    // Different sessionDomain (e.g. future SSH host) must reject pane drops.
    WorklaneModel *sshTab =
        ws.createTab(QStringLiteral("Remote"), QString(), QStringLiteral("ssh://host"));
    QVERIFY(!sshTab->canAcceptPaneFrom(tab1));
    QVERIFY(!ws.canMovePane(p0Split, 2));
    QVERIFY(!ws.movePane(p0Split, 2));

    // Reorder tabs.
    QVERIFY(ws.moveTab(2, 0));
    QCOMPARE(ws.worklaneAt(0), sshTab);
    QCOMPARE(ws.worklaneAt(1), tab0);
    QCOMPARE(ws.worklaneAt(2), tab1);
  }

  void testAlertsAndSidebarModel() {
    WorkspaceModel ws(nullptr, makeStubSession);
    SidebarModel sidebar(&ws);

    WorklaneModel *tab0 = ws.createTab(QStringLiteral("Dev"));
    const quint64 p0 = tab0->activePaneId();
    tab0->setPaneTitle(p0, QStringLiteral("Terminal"));
    tab0->setPaneProcessName(p0, QStringLiteral("fish"));
    tab0->setPanePwd(p0, QDir::homePath() + QStringLiteral("/projects"));

    const quint64 p1 = tab0->addColumn();
    tab0->setPaneTitle(p1, QStringLiteral("build"));
    tab0->setPanePwd(p1, QDir::homePath());

    // Bell on inactive pane sets alert flag.
    tab0->markPaneAlert(p0, true);
    QVERIFY(tab0->paneHasAlert(p0));
    QVERIFY(tab0->hasAnyAlert());

    QCOMPARE(sidebar.tabRowCount(), 1);
    QCOMPARE(sidebar.laneRowCount(), 2);
    QCOMPARE(sidebar.rowCount(), 3);

    // Lane row 1 is p0 (semantic title falls back to processName "fish").
    QCOMPARE(sidebar.data(sidebar.index(1, 0), SidebarModel::ItemTypeRole).toInt(),
             static_cast<int>(SidebarModel::TypeLane));
    QCOMPARE(sidebar.data(sidebar.index(1, 0), SidebarModel::TitleRole).toString(),
             QStringLiteral("fish"));
    QCOMPARE(sidebar.data(sidebar.index(1, 0), SidebarModel::PwdRole).toString(),
             QStringLiteral("~/projects"));
    QCOMPARE(sidebar.data(sidebar.index(1, 0), SidebarModel::ColTagRole).toString(),
             QStringLiteral("Col 1/2"));
    QVERIFY(sidebar.data(sidebar.index(1, 0), SidebarModel::HasAlertRole).toBool());

    // Activating row 1 focuses p0 and clears its alert.
    sidebar.activateRow(1);
    QCOMPARE(tab0->activePaneId(), p0);
    QVERIFY(!tab0->paneHasAlert(p0));
    QVERIFY(!tab0->hasAnyAlert());
  }

  void testNullSessionInjectionAllowed() {
    // Passing default empty factory keeps sessions null without crashing.
    WorklaneModel wl;
    wl.setViewportSize(800, 600);
    const quint64 p0 = wl.activePaneId();
    QVERIFY(p0 != 0);
    QCOMPARE(wl.sessionForPane(p0), nullptr);
    QCOMPARE(wl.sessionObject(p0), nullptr);
    QVERIFY(wl.splitVertical(p0) != 0);
    QCOMPARE(wl.paneCount(), 2);
  }

  void testPanesRoleIsStrictlyStructural() {
    WorklaneModel wl(nullptr, QString(), makeStubSession);
    wl.setViewportSize(1000, 600);
    const quint64 p0 = wl.activePaneId();
    const quint64 p1 = wl.splitVertical(p0);
    const quint64 p2 = wl.addColumn();

    const QVariantList col0Panes =
        wl.data(wl.index(0, 0), WorklaneModel::PanesRole).toList();
    QCOMPARE(col0Panes.size(), 2);
    QCOMPARE(col0Panes[0].toULongLong(), p0);
    QCOMPARE(col0Panes[1].toULongLong(), p1);

    QSignalSpy dataSpy(&wl, &QAbstractItemModel::dataChanged);
    wl.setPaneTitle(p0, QStringLiteral("shell"));
    wl.setPanePwd(p0, QStringLiteral("/tmp/a"));
    wl.setPaneProcessName(p0, QStringLiteral("zsh"));
    wl.setActivePane(p1);
    wl.setActivePane(p2);
    wl.setActivePane(p0);
    wl.markPaneAlert(p1, true);
    wl.clearPaneAlert(p1);
    wl.toggleSplitZoom();
    wl.unzoom();
    wl.setSplitHeightRatio(0, 0, 0.4);
    wl.setViewportSize(1200, 700);

    for (const QList<QVariant> &args : dataSpy) {
      const QList<int> roles = args.at(2).value<QList<int>>();
      QVERIFY2(!roles.isEmpty(),
               "Non-structural update must never emit unfiltered dataChanged");
      QVERIFY2(!roles.contains(WorklaneModel::PanesRole),
               "Non-structural update must never emit PanesRole");
    }

    dataSpy.clear();
    const quint64 p3 = wl.splitVertical(p2);
    QVERIFY(p3 != 0);
    bool sawPanesRole = false;
    for (const QList<QVariant> &args : dataSpy) {
      const QList<int> roles = args.at(2).value<QList<int>>();
      if (roles.contains(WorklaneModel::PanesRole)) {
        sawPanesRole = true;
      }
    }
    QVERIFY(sawPanesRole);
  }

  void testSidebarSuspendedWhenInactive() {
    WorkspaceModel ws(nullptr, makeStubSession);
    SidebarModel sidebar(&ws);
    sidebar.setActive(false);

    QSignalSpy resetSpy(&sidebar, &QAbstractItemModel::modelReset);
    QSignalSpy rebuiltSpy(&sidebar, &SidebarModel::rebuilt);

    WorklaneModel *tab0 = ws.createTab(QStringLiteral("Work"));
    const quint64 p0 = tab0->activePaneId();
    const quint64 p1 = tab0->splitVertical(p0);
    const quint64 p2 = tab0->addColumn();
    for (int i = 0; i < 10; ++i) {
      tab0->setPaneTitle(p0, QStringLiteral("title-%1").arg(i));
      tab0->setPanePwd(p0, QStringLiteral("/tmp/%1").arg(i));
      tab0->setActivePane((i % 3 == 0) ? p0 : ((i % 3 == 1) ? p1 : p2));
    }
    QCOMPARE(resetSpy.count(), 0);
    QCOMPARE(rebuiltSpy.count(), 0);

    sidebar.setActive(true);
    QCOMPARE(resetSpy.count(), 1);
    QCOMPARE(rebuiltSpy.count(), 1);
    QCOMPARE(sidebar.tabRowCount(), 1);
    QCOMPARE(sidebar.laneRowCount(), 3);

    // Toggling inactive->active with no workspace mutations does not rebuild.
    sidebar.setActive(false);
    sidebar.setActive(true);
    QCOMPARE(resetSpy.count(), 1);
    QCOMPARE(rebuiltSpy.count(), 1);
  }

  void testNeighborTakeoverAndNoRightGap() {
    WorklaneModel wl(nullptr, QString(), makeStubSession);
    wl.setViewportSize(1400, 600);

    const quint64 c0 = wl.activePaneId();
    const quint64 c1 = wl.addColumn();
    QVERIFY(c0 != 0 && c1 != 0);

    const int sep = wl.separatorWidth();
    auto totalWidth = [&]() {
      int sum = wl.columnCount() * sep;
      for (int i = 0; i < wl.columnCount(); ++i) {
        sum += wl.columnWidth(i);
      }
      return sum;
    };

    // Shrinking Col 0 transfers width to Col 1 with zero right gap.
    wl.setColumnWidth(0, 320);
    QCOMPARE(wl.columnWidth(0), 320);
    QCOMPARE(totalWidth(), 1400);
    QCOMPARE(wl.canvasWidth(), 1400);

    // Growing Col 0 back shrinks Col 1 cleanly without spawning overflow.
    wl.setColumnWidth(0, 700);
    QCOMPARE(wl.columnWidth(0), 700);
    QCOMPARE(totalWidth(), 1400);
    QCOMPARE(wl.canvasWidth(), 1400);

    // Growing Col 0 past Col 1's minColumnWidth transitions smoothly into overflow.
    const int maxW = WorklaneModel::maxColumnWidth(1400);
    wl.setColumnWidth(0, maxW);
    QCOMPARE(wl.columnWidth(0), maxW);
    QVERIFY(totalWidth() > 1400);
    QCOMPARE(wl.canvasWidth(), totalWidth());

    // 3 columns at 1200 px: shrinking any column never leaves totalW < 1200.
    wl.setViewportSize(1200, 600);
    const quint64 c2 = wl.addColumn();
    QVERIFY(c2 != 0);
    wl.equalizeSplits();
    QCOMPARE(totalWidth(), 1200);

    const int minW = WorklaneModel::minColumnWidth(1200);
    wl.setColumnWidth(0, minW);
    QVERIFY(totalWidth() >= 1200);
    wl.setColumnWidth(1, minW);
    QVERIFY(totalWidth() >= 1200);
    wl.setColumnWidth(2, minW);
    QVERIFY(totalWidth() >= 1200);

    // Closing a column expands the remaining 2 columns to fill 1200 px with zero gap.
    QVERIFY(wl.closePane(c2));
    QCOMPARE(wl.columnCount(), 2);
    QCOMPARE(totalWidth(), 1200);
    QCOMPARE(wl.canvasWidth(), 1200);
  }
};

QTEST_MAIN(TestWorklaneModel)
#include "test_worklane_model.moc"
