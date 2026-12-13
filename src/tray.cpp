#include "tray.h"

#include "backend.h"
#include "theme.h"

#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusPendingReply>
#include <QPainter>
#include <QtEndian>

namespace {
const QString instance = "io.github.prbell.App";
const QString itemPath = "/StatusNotifierItem";
const QString watcher = "org.kde.StatusNotifierWatcher";
const QString notifications = "org.freedesktop.Notifications";
const QString notificationPath = "/org/freedesktop/Notifications";
}

QDBusArgument &operator<<(QDBusArgument &out, const IconImage &image) {
    out.beginStructure();
    out << image.width << image.height << image.pixels;
    out.endStructure();
    return out;
}

const QDBusArgument &operator>>(const QDBusArgument &in, IconImage &image) {
    in.beginStructure();
    in >> image.width >> image.height >> image.pixels;
    in.endStructure();
    return in;
}

QDBusArgument &operator<<(QDBusArgument &out, const TrayToolTip &tip) {
    out.beginStructure();
    out << tip.iconName << tip.icons << tip.title << tip.description;
    out.endStructure();
    return out;
}

const QDBusArgument &operator>>(const QDBusArgument &in, TrayToolTip &tip) {
    in.beginStructure();
    in >> tip.iconName >> tip.icons >> tip.title >> tip.description;
    in.endStructure();
    return in;
}

bool Tray::claimInstance(bool background) {
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || bus.registerService(instance))
        return true;
    if (!background) {
        auto call = QDBusMessage::createMethodCall(instance, itemPath, "org.kde.StatusNotifierItem", "ShowPanel");
        bus.call(call, QDBus::NoBlock);
    }
    return false;
}

Tray::Tray(Backend &backend, Theme &theme, QQuickWindow &window)
    : m_backend(backend), m_theme(theme), m_window(window),
      m_watcher(watcher, QDBusConnection::sessionBus(), QDBusServiceWatcher::WatchForOwnerChange) {
    qDBusRegisterMetaType<IconImage>();
    qDBusRegisterMetaType<IconImages>();
    qDBusRegisterMetaType<TrayToolTip>();
    auto bus = QDBusConnection::sessionBus();
    m_registered = bus.registerObject(itemPath, this, QDBusConnection::ExportAllProperties
                                       | QDBusConnection::ExportAllSignals | QDBusConnection::ExportAllSlots);
    connect(&m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        if (owner.isEmpty())
            m_backend.setTrayAvailable(false);
        else
            registerItem();
    });
    connect(&backend, &Backend::stateChanged, this, &Tray::update);
    connect(&theme, &Theme::changed, this, &Tray::update);
    connect(&backend, &Backend::newItems, this, &Tray::notify);
    bus.connect(notifications, notificationPath, notifications, "ActionInvoked", this,
                SLOT(onAction(uint,QString)));
    registerItem();
}

void Tray::registerItem() {
    if (!m_registered) {
        m_backend.setTrayAvailable(false);
        ShowPanel();
        return;
    }
    auto call = QDBusMessage::createMethodCall(watcher, "/StatusNotifierWatcher", watcher, "RegisterStatusNotifierItem");
    call << itemPath;
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, pending] {
        m_backend.setTrayAvailable(!pending->isError());
        pending->deleteLater();
    });
}

void Tray::ShowPanel() {
    m_window.show();
}

void Tray::Activate(int, int) {
    if (m_window.isVisible())
        m_window.hide();
    else
        ShowPanel();
}

void Tray::SecondaryActivate(int, int) { m_backend.refresh(); }
void Tray::ContextMenu(int, int) { ShowPanel(); }

void Tray::update() {
    emit NewTitle();
    emit NewToolTip();
    emit NewIcon();
}

QString Tray::summary(int reviews, int authored, int comments) const {
    QStringList counts;
    if (reviews)
        counts << tr("%Ln to review", "", reviews);
    if (authored)
        counts << tr("%Ln of mine", "", authored);
    if (comments)
        counts << tr("%Ln unread threads", "", comments);
    return counts.isEmpty() ? tr("All caught up") : counts.join("  ·  ");
}

QString Tray::title() const {
    if (!m_backend.error().isEmpty())
        return "PR Bell  ·  " + m_backend.error();
    if (!m_backend.ready())
        return "PR Bell  ·  " + tr("Checking GitHub…");
    return "PR Bell  ·  " + summary(m_backend.reviews().size(), m_backend.authored().size(),
                                   m_backend.comments().size());
}

IconImages Tray::icon() const {
    IconImages images;
    for (int size : {22, 32, 48, 64}) {
        QImage image(size, size, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(size / 32.0, size / 32.0);
        painter.setPen(QPen(m_theme.foreground(), 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawLine(7, 10, 7, 21);
        painter.drawEllipse(QPointF(7, 6), 3.5, 3.5);
        painter.drawEllipse(QPointF(7, 25), 3.5, 3.5);
        painter.drawPolyline(QPolygonF{{19, 3}, {15, 7}, {19, 11}});
        painter.drawPolyline(QPolygonF{{16, 7}, {25, 7}, {25, 21}});
        const bool error = !m_backend.error().isEmpty();
        if (error || m_backend.total()) {
            painter.setBrush(error ? m_theme.colors().value("red").value<QColor>() : m_theme.accent());
            painter.setPen(QPen(m_theme.background(), 2.0));
            painter.drawEllipse(QPointF(23, 23), 8, 8);
        } else {
            painter.drawEllipse(QPointF(25, 25), 3.5, 3.5);
        }
        painter.end();
        // StatusNotifierItem pixmaps use network byte order for ARGB.
        QByteArray bytes(image.sizeInBytes(), Qt::Uninitialized);
        qToBigEndian<quint32>(image.constBits(), size * size, bytes.data());
        images.append({size, size, bytes});
    }
    return images;
}

void Tray::notify(int reviews, int authored, int comments) {
    auto call = QDBusMessage::createMethodCall(notifications, notificationPath, notifications, "Notify");
    call << QString("PR Bell") << uint(0) << QString("prbell") << QString("PR Bell")
         << summary(reviews, authored, comments) << QStringList{"default", tr("Open PR Bell")}
         << QVariantMap{{"desktop-entry", "prbell"}} << -1;
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, pending] {
        const QDBusPendingReply<uint> reply = *pending;
        m_backend.setNotificationError(reply.isError());
        if (!reply.isError())
            m_notificationId = reply.value();
        pending->deleteLater();
    });
}

void Tray::onAction(uint id, const QString &action) {
    if (id && id == m_notificationId && action == "default")
        ShowPanel();
}
