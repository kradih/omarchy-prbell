#include "backend.h"

#include <QProcess>
#include <QStandardPaths>

Backend::Backend(GitHub &github, const QString &settingsFile)
    : m_gh(github),
      m_settings(settingsFile.isEmpty()
                     ? QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/preferences.ini"
                     : settingsFile, QSettings::IniFormat),
      m_minutes(qBound(1, m_settings.value("minutes", 5).toInt(), 1440)),
      m_alerts(m_settings.value("alerts", true).toBool()) {
    m_timer.setSingleShot(true);
    m_cooldown.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);
    m_cooldown.setTimerType(Qt::PreciseTimer);
    connect(&m_cooldown, &QTimer::timeout, this, &Backend::stateChanged);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        // Both timers may expire in the same event loop iteration.
        if (m_cooldown.isActive())
            m_timer.start(qMax(1, m_cooldown.remainingTime()));
        else
            refresh();
    });
    connect(&m_gh, &GitHub::received, this, &Backend::receive);
    connect(&m_gh, &GitHub::failed, this, &Backend::finish);
}

void Backend::setMinutes(int minutes) {
    if (minutes < 1 || minutes > 1440 || minutes == m_minutes)
        return;
    m_minutes = minutes;
    if (!m_busy && m_finished.isValid())
        schedule();
    save();
}

void Backend::setAlerts(bool enabled) {
    if (m_alerts == enabled)
        return;
    m_alerts = enabled;
    m_notificationError = false;
    save();
}

void Backend::save() {
    m_settings.setValue("minutes", m_minutes);
    m_settings.setValue("alerts", m_alerts);
    m_settings.sync();
    emit settingsChanged();
    emit stateChanged();
}

void Backend::setTrayAvailable(bool available) {
    m_trayAvailable = available;
    emit stateChanged();
}

void Backend::setNotificationError(bool failed) {
    m_notificationError = failed;
    emit stateChanged();
}

bool Backend::openItem(const QUrl &url) {
    if (!m_previous.values().contains(url))
        return false;
    // Let the desktop open the link independently of the panel's Wayland surface.
    m_browserError = !QProcess::startDetached("xdg-open", {url.toString(QUrl::FullyEncoded)});
    emit stateChanged();
    return !m_browserError;
}

void Backend::refresh() {
    if (!canRefresh())
        return;
    m_timer.stop();
    m_busy = true;
    emit stateChanged();
    m_gh.fetch();
}

void Backend::schedule() {
    const int delay = qMax(m_minutes * 60, qMin(m_gh.minimumDelay(), 86400));
    m_nextCheck = m_finished.addSecs(delay);
    m_timer.start(qBound(1LL, QDateTime::currentDateTime().msecsTo(m_nextCheck), 86400000LL));
}

void Backend::finish(GitHub::Error error) {
    m_busy = false;
    m_error = error;
    m_finished = QDateTime::currentDateTime();
    if (error == GitHub::None)
        m_checked = m_finished;
    if (error == GitHub::None || error == GitHub::RateLimit || m_gh.minimumDelay() > 60)
        m_cooldown.start(qMin(m_gh.minimumDelay(), 86400) * 1000);
    schedule();
    emit stateChanged();
}

void Backend::receive(const QList<Entry> &entries) {
    QVariantList reviews, authored, comments;
    QHash<QString, QUrl> current;
    int newReviews = 0, newAuthored = 0, newComments = 0;
    for (const Entry &row : entries) {
        const QString key = row.identity();
        const bool fresh = m_previous.value(key) != row.url;
        current.insert(key, row.url);
        const QVariantMap data{{"repo", row.repository}, {"number", row.number}, {"title", row.title},
                               {"url", row.url}, {"updated", row.updated.toLocalTime()}};
        switch (row.kind) {
        case Entry::Review: reviews.append(data); newReviews += fresh; break;
        case Entry::Authored: authored.append(data); newAuthored += fresh; break;
        case Entry::Comment: comments.append(data); newComments += fresh; break;
        }
    }
    m_previous = current;
    if (m_reviews != reviews || m_authored != authored || m_comments != comments) {
        m_reviews = reviews;
        m_authored = authored;
        m_comments = comments;
        emit inboxChanged();
    }
    finish(GitHub::None);
    if (m_alerts && (newReviews || newAuthored || newComments))
        emit newItems(newReviews, newAuthored, newComments);
}

QString Backend::error() const {
    switch (m_error) {
    case GitHub::Missing: return tr("Install GitHub CLI (gh) to check your inbox.");
    case GitHub::Login: return tr("Sign in with gh auth login, then refresh.");
    case GitHub::Permission: return tr("GitHub denied access. Check repo and notifications permissions in gh.");
    case GitHub::RateLimit: return tr("GitHub rate limit reached. PR Bell will retry automatically.");
    case GitHub::Timeout: return tr("GitHub timed out. PR Bell will retry automatically.");
    case GitHub::Network: return tr("Could not reach GitHub. Check your connection and gh auth status.");
    case GitHub::Invalid: return tr("GitHub returned an unexpected response.");
    case GitHub::Incomplete: return tr("GitHub returned incomplete results. Try again later.");
    case GitHub::None: break;
    }
    if (m_settings.status() != QSettings::NoError)
        return tr("Could not read or save preferences.");
    if (!m_trayAvailable)
        return tr("System tray unavailable. Keep this window open for alerts.");
    if (m_notificationError)
        return tr("Could not deliver a desktop notification.");
    if (m_browserError)
        return tr("Could not open your browser.");
    return {};
}
