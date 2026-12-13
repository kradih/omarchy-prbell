#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

class Watcher : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
public:
    QStringList items;
public slots:
    void RegisterStatusNotifierItem(const QString &item) { items << item; }
};

class Notifications : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    QStringList bodies, actions;
public slots:
    uint Notify(const QString &, uint, const QString &, const QString &, const QString &body,
                const QStringList &actionList, const QVariantMap &, int) {
        bodies << body;
        actions = actionList;
        return 42;
    }
signals:
    void ActionInvoked(uint id, const QString &action);
};

class TrayTests : public QObject {
    Q_OBJECT
private slots:
    void trayLifecycle() {
        // CTest supplies a private bus. Never take the desktop's services.
        QVERIFY(qEnvironmentVariableIsSet("PRBELL_PRIVATE_BUS"));
        auto bus = QDBusConnection::sessionBus();
        Watcher watcher;
        Notifications notifications;
        QVERIFY(bus.registerService("org.kde.StatusNotifierWatcher"));
        QVERIFY(bus.registerObject("/StatusNotifierWatcher", &watcher, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService("org.freedesktop.Notifications"));
        QVERIFY(bus.registerObject("/org/freedesktop/Notifications", &notifications,
                                   QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals));

        QTemporaryDir home;
        const QString app = QCoreApplication::applicationDirPath() + "/prbell";
        const QString fixtures = QFileInfo(QFINDTESTDATA("fixtures/gh")).absolutePath();
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("PATH", fixtures + ":" + env.value("PATH"));
        env.insert("HOME", home.path());
        env.insert("XDG_CONFIG_HOME", home.path());
        env.insert("QT_QUICK_BACKEND", "software");
        env.insert("QT_FORCE_STDERR_LOGGING", "1");
        env.remove("HYPRLAND_INSTANCE_SIGNATURE");
        env.remove("QT_QPA_PLATFORMTHEME");
        env.remove("OMARCHY_LOOK_SCREENSHOT");
        QProcess process;
        process.setProcessEnvironment(env);
        process.setProcessChannelMode(QProcess::ForwardedChannels);
        process.start(app, {"--background"});
        QVERIFY(process.waitForStarted());
        QTRY_COMPARE(watcher.items, QStringList{"/StatusNotifierItem"});
        QTRY_COMPARE(notifications.bodies.size(), 1);
        QCOMPARE(notifications.bodies.first(), "5 to review  ·  2 of mine  ·  2 unread threads");
        QCOMPARE(notifications.actions.value(0), "default");

        QDBusInterface item("io.github.prbell.App", "/StatusNotifierItem", "org.kde.StatusNotifierItem", bus);
        QVERIFY(item.isValid());
        QCOMPARE(item.property("Id").toString(), "prbell");
        QCOMPARE(item.property("Status").toString(), "Active");
        QVERIFY(item.property("Title").toString().contains(notifications.bodies.first()));
        QDBusInterface props(item.service(), item.path(), "org.freedesktop.DBus.Properties", bus);
        QDBusReply<QDBusVariant> value = props.call("Get", item.interface(), QString("IconPixmap"));
        QVERIFY(value.isValid());
        const auto pixmap = value.value().variant().value<QDBusArgument>();
        QCOMPARE(pixmap.currentSignature(), "a(iiay)");
        pixmap.beginArray();
        QVERIFY(!pixmap.atEnd());
        while (!pixmap.atEnd()) {
            int w, h;
            QByteArray pixels;
            pixmap.beginStructure();
            pixmap >> w >> h >> pixels;
            pixmap.endStructure();
            QVERIFY(w >= 16 && h == w);
            QCOMPARE(pixels.size(), w*h*4);
        }
        pixmap.endArray();
        const QDBusReply<QDBusVariant> tip = props.call("Get", item.interface(), QString("ToolTip"));
        QVERIFY(tip.isValid());
        const auto tooltip = tip.value().variant().value<QDBusArgument>();
        QCOMPARE(tooltip.currentSignature(), "(sa(iiay)ss)");
        tooltip.beginStructure();
        QString iconName, title, description;
        tooltip >> iconName;
        tooltip.beginArray();
        QVERIFY(tooltip.atEnd());
        tooltip.endArray();
        tooltip >> title >> description;
        tooltip.endStructure();
        QCOMPARE(title, item.property("Title").toString());
        QVERIFY(item.call("Activate", 0, 0).type() == QDBusMessage::ReplyMessage);
        emit notifications.ActionInvoked(42, "default");

        QProcess second;
        second.setProcessEnvironment(env);
        second.start(app, QStringList{});
        QVERIFY(second.waitForFinished(4000));
        QCOMPARE(second.exitCode(), 0);
        QCOMPARE(watcher.items.size(), 1);
        QCOMPARE(notifications.bodies.size(), 1);
        QVERIFY(bus.unregisterService("org.kde.StatusNotifierWatcher"));
        QVERIFY(bus.registerService("org.kde.StatusNotifierWatcher"));
        QTRY_COMPARE(watcher.items.size(), 2);
        process.terminate();
        QVERIFY(process.waitForFinished());
    }
};

QTEST_GUILESS_MAIN(TrayTests)
#include "tray_tests.moc"
