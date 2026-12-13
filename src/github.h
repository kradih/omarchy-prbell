#pragma once

#include <QDateTime>
#include <QProcess>
#include <QTimer>
#include <QUrl>

struct Entry {
    enum Kind { Review, Comment, Authored };
    Kind kind;
    QString repository;
    QString number;
    QString title;
    QUrl url;
    QDateTime updated;

    // A push to a PR already awaiting review is not another review request.
    QString identity() const;
};

class GitHub : public QObject {
    Q_OBJECT
public:
    enum Error { None, Missing, Login, Permission, RateLimit, Network, Timeout, Invalid, Incomplete };
    explicit GitHub(const QString &command = "gh");
    ~GitHub() override;
    void fetch();
    int minimumDelay() const { return m_minimum; }

signals:
    void received(const QList<Entry> &entries);
    void failed(GitHub::Error error);

private:
    void request();
    void complete(int code, QProcess::ExitStatus status);
    void consume(const QByteArray &body, bool more);

    QString m_command;
    QProcess m_process;
    QTimer m_timeout;
    bool m_expired = false;
    int m_minimum = 60;
    Entry::Kind m_kind = Entry::Review;
    int m_page = 1;
    QList<Entry> m_items;
};
