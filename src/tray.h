#pragma once

#include <QDBusArgument>
#include <QDBusServiceWatcher>
#include <QQuickWindow>

class Backend;
class Theme;

struct IconImage {
    int width;
    int height;
    QByteArray pixels;
};
using IconImages = QList<IconImage>;
Q_DECLARE_METATYPE(IconImage)
Q_DECLARE_METATYPE(IconImages)

struct TrayToolTip {
    QString iconName;
    IconImages icons;
    QString title;
    QString description;
};
Q_DECLARE_METATYPE(TrayToolTip)

class Tray : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierItem")
    Q_PROPERTY(QString Category READ category CONSTANT)
    Q_PROPERTY(QString Id READ id CONSTANT)
    Q_PROPERTY(QString Title READ title NOTIFY NewTitle)
    Q_PROPERTY(TrayToolTip ToolTip READ toolTip NOTIFY NewToolTip)
    Q_PROPERTY(QString Status READ status CONSTANT)
    Q_PROPERTY(QString IconName READ iconName CONSTANT)
    Q_PROPERTY(IconImages IconPixmap READ icon NOTIFY NewIcon)
    Q_PROPERTY(bool ItemIsMenu READ itemIsMenu CONSTANT)
    Q_PROPERTY(QDBusObjectPath Menu READ menu CONSTANT)

public:
    Tray(Backend &backend, Theme &theme, QQuickWindow &window);
    QString category() const { return "Communications"; }
    QString id() const { return "prbell"; }
    QString status() const { return "Active"; }
    QString iconName() const { return {}; }
    bool itemIsMenu() const { return false; }
    QDBusObjectPath menu() const { return QDBusObjectPath("/NO_DBUSMENU"); }
    QString title() const;
    TrayToolTip toolTip() const { return {{}, {}, title(), {}}; }
    IconImages icon() const;
    void update();
    static bool claimInstance(bool background);

public slots:
    void ShowPanel();
    void Activate(int x, int y);
    void SecondaryActivate(int x, int y);
    void ContextMenu(int x, int y);
    void Scroll(int, const QString &) {}

signals:
    void NewTitle();
    void NewIcon();
    void NewToolTip();

private slots:
    void onAction(uint id, const QString &action);

private:
    void registerItem();
    void notify(int reviews, int authored, int comments);
    QString summary(int reviews, int authored, int comments) const;
    Backend &m_backend;
    Theme &m_theme;
    QQuickWindow &m_window;
    QDBusServiceWatcher m_watcher;
    uint m_notificationId = 0;
    bool m_registered = false;
};
