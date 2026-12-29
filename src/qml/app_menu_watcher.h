#pragma once

#include <QDBusServiceWatcher>
#include <QObject>
#include <QTimer>

namespace khostty::qml {

/**
 * Watches org/com.canonical.AppMenu.Registrar on the session D-Bus so the
 * in-window QQC2 MenuBar hides automatically when Plasma Global Menu is active
 * and defaults to visible (config.showMenuBar == true) when it is not.
 */
class AppMenuWatcher : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool appMenuAvailable READ appMenuAvailable NOTIFY appMenuAvailableChanged)

public:
    static constexpr const char* kRegistrarService = "com.canonical.AppMenu.Registrar";

    explicit AppMenuWatcher(QObject* parent = nullptr);
    ~AppMenuWatcher() override = default;

    [[nodiscard]] bool appMenuAvailable() const { return m_appMenuAvailable; }

    Q_INVOKABLE void refresh();

    // Test hook to override D-Bus detection without a registrar daemon.
    void setAvailableOverride(bool available);

signals:
    void appMenuAvailableChanged(bool available);

private:
    void setAvailable(bool available);
    void checkServiceRegistered();

    bool m_appMenuAvailable = false;
    bool m_hasOverride = false;
    QDBusServiceWatcher* m_watcher = nullptr;
    QTimer m_graceTimer;
};

} // namespace khostty::qml
