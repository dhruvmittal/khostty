#include "qml/app_menu_watcher.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>

namespace khostty::qml {

AppMenuWatcher::AppMenuWatcher(QObject* parent)
    : QObject(parent) {
    m_graceTimer.setSingleShot(true);
    m_graceTimer.setInterval(250);
    connect(&m_graceTimer, &QTimer::timeout, this, &AppMenuWatcher::checkServiceRegistered);

    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        m_watcher = new QDBusServiceWatcher(
            QLatin1String(kRegistrarService),
            bus,
            QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration,
            this);
        connect(m_watcher, &QDBusServiceWatcher::serviceRegistered, this, [this](const QString&) {
            if (!m_hasOverride) {
                setAvailable(true);
            }
        });
        connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString&) {
            if (!m_hasOverride) {
                // Brief grace period avoids menu bar flicker during plasmashell restarts.
                m_graceTimer.start();
            }
        });
        checkServiceRegistered();
    }
}

void AppMenuWatcher::refresh() {
    if (!m_hasOverride) {
        checkServiceRegistered();
    }
}

void AppMenuWatcher::setAvailableOverride(bool available) {
    m_hasOverride = true;
    m_graceTimer.stop();
    setAvailable(available);
}

void AppMenuWatcher::checkServiceRegistered() {
    if (m_hasOverride) {
        return;
    }
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        setAvailable(false);
        return;
    }
    QDBusConnectionInterface* iface = bus.interface();
    if (!iface) {
        setAvailable(false);
        return;
    }
    const QDBusReply<bool> reply = iface->isServiceRegistered(QLatin1String(kRegistrarService));
    setAvailable(reply.isValid() && reply.value());
}

void AppMenuWatcher::setAvailable(bool available) {
    if (m_appMenuAvailable == available) {
        return;
    }
    m_appMenuAvailable = available;
    emit appMenuAvailableChanged(m_appMenuAvailable);
}

} // namespace khostty::qml
