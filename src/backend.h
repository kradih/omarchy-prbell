#pragma once

#include "github.h"
#include <QSettings>
#include <QVariantList>

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList reviews READ reviews NOTIFY inboxChanged)
    Q_PROPERTY(QVariantList authored READ authored NOTIFY inboxChanged)
    Q_PROPERTY(QVariantList comments READ comments NOTIFY inboxChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged)
    Q_PROPERTY(bool canRefresh READ canRefresh NOTIFY stateChanged)
    Q_PROPERTY(QDateTime checked READ checked NOTIFY stateChanged)
    Q_PROPERTY(QDateTime nextCheck READ nextCheck NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(bool trayAvailable READ trayAvailable NOTIFY stateChanged)
    Q_PROPERTY(int minutes READ minutes WRITE setMinutes NOTIFY settingsChanged)
    Q_PROPERTY(bool alerts READ alerts WRITE setAlerts NOTIFY settingsChanged)

public:
    explicit Backend(GitHub &github, const QString &settingsFile = {});
    QVariantList reviews() const { return m_reviews; }
    QVariantList authored() const { return m_authored; }
    QVariantList comments() const { return m_comments; }
    int total() const { return m_reviews.size() + m_authored.size() + m_comments.size(); }
    int minutes() const { return m_minutes; }
    void setMinutes(int minutes);
    bool alerts() const { return m_alerts; }
    void setAlerts(bool enabled);
    bool busy() const { return m_busy; }
    bool ready() const { return m_checked.isValid(); }
    bool canRefresh() const { return !m_busy && !m_cooldown.isActive(); }
    QDateTime checked() const { return m_checked; }
    QDateTime nextCheck() const { return m_nextCheck; }
    bool trayAvailable() const { return m_trayAvailable; }
    void setTrayAvailable(bool available);
    void setNotificationError(bool failed);
    QString error() const;
    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool openItem(const QUrl &url);

signals:
    void inboxChanged();
    void stateChanged();
    void settingsChanged();
    void newItems(int reviews, int authored, int comments);

private:
    void save();
    void schedule();
    void finish(GitHub::Error error);
    void receive(const QList<Entry> &entries);

    GitHub &m_gh;
    QSettings m_settings;
    int m_minutes;
    bool m_alerts;
    bool m_trayAvailable = true;
    bool m_notificationError = false;
    bool m_browserError = false;
    bool m_busy = false;
    GitHub::Error m_error = GitHub::None;
    QDateTime m_checked, m_nextCheck, m_finished;
    QTimer m_timer, m_cooldown;
    QVariantList m_reviews, m_authored, m_comments;
    QHash<QString, QUrl> m_previous;
};
