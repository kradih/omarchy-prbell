#include "github.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <optional>

namespace {

// Derive links from GitHub repository names and numeric IDs only. Neither
// titles nor URLs supplied by a repository are passed to a shell or browser.
std::optional<Entry> entry(const QJsonObject &item, Entry::Kind kind) {
    const bool comment = kind == Entry::Comment;
    const auto subject = item.value("subject").toObject();
    const QString type = subject.value("type").toString();
    if (comment && (!item.value("unread").toBool() || (type != "Issue" && type != "PullRequest")))
        return {};

    static const QRegularExpression web("^https://github\\.com/([a-zA-Z0-9._-]+/[a-zA-Z0-9._-]+)/pull/([0-9]+)$");
    static const QRegularExpression api("^https://api\\.github\\.com/repos/([a-zA-Z0-9._-]+/[a-zA-Z0-9._-]+)/(?:pulls|issues)/([0-9]+)$");
    const auto match = comment ? api.match(subject.value("url").toString())
                               : web.match(item.value("html_url").toString());
    if (!match.hasMatch())
        return {};
    const QString repo = match.captured(1);
    const QString number = match.captured(2);
    const QString path = comment && type == "Issue" ? "/issues/" : "/pull/";
    QUrl url("https://github.com/" + repo + path + number);
    if (comment) {
        // The reason describes why we are subscribed. Even "comment" can
        // accompany a merge, so require a link to an actual comment or review.
        const QString latest = subject.value("latest_comment_url").toString();
        const QString prefix = "https://api.github.com/repos/" + repo + "/";
        if (!latest.startsWith(prefix))
            return {};
        const QString suffix = latest.mid(prefix.size());
        static const QRegularExpression link("^(issues/comments|pulls/comments|pulls/[0-9]+/reviews)/([0-9]+)$");
        const auto target = link.match(suffix);
        if (!target.hasMatch())
            return {};
        const QString part = target.captured(1);
        const QString anchor = part == "issues/comments" ? "issuecomment-"
                               : part == "pulls/comments" ? "discussion_r" : "pullrequestreview-";
        url.setFragment(anchor + target.captured(2));
    }
    const QString title = (comment ? subject : item).value("title").toString().simplified();
    const QDateTime updated = QDateTime::fromString(item.value("updated_at").toString(), Qt::ISODate);
    return Entry{kind, repo, number, title, url, updated};
}

} // namespace

QString Entry::identity() const {
    return QString::number(kind) + "/" + repository + "/" + number;
}

GitHub::GitHub(const QString &command) : m_command(command) {
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("GH_PROMPT_DISABLED", "1");
    env.insert("GH_NO_UPDATE_NOTIFIER", "1");
    env.insert("NO_COLOR", "1");
    env.remove("GH_DEBUG");
    m_process.setProcessEnvironment(env);
    m_process.setStandardInputFile(QProcess::nullDevice());
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        m_expired = true;
        m_process.kill();
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            m_timeout.stop();
            emit failed(Missing);
        }
    });
    connect(&m_process, &QProcess::finished, this, &GitHub::complete);
}

GitHub::~GitHub() {
    m_process.disconnect();
    if (m_process.state() != QProcess::NotRunning)
        m_process.kill();
}

void GitHub::fetch() {
    m_kind = Entry::Review;
    m_page = 1;
    m_minimum = 60;
    m_items.clear();
    request();
}

void GitHub::request() {
    const QString endpoint = m_kind == Entry::Comment
        ? "notifications?all=false"
        : QString("search/issues?q=is%3Apr+is%3Aopen+")
              + (m_kind == Entry::Review ? "review-requested" : "author") + "%3A%40me&sort=updated";
    m_expired = false;
    m_timeout.start(30000);
    m_process.start(m_command, {"api", "--hostname", "github.com", "--include",
                                endpoint + "&per_page=100&page=" + QString::number(m_page)});
}

void GitHub::complete(int code, QProcess::ExitStatus status) {
    m_timeout.stop();
    const auto output = m_process.readAllStandardOutput().replace("\r\n", "\n");
    const QByteArray error = m_process.readAllStandardError().toLower();
    const int split = output.indexOf("\n\n");
    const auto headers = output.left(qMax(0, split)).toLower();
    const auto http = headers.split('\n').value(0).split(' ').value(1).toInt();
    bool more = false;
    for (const auto &line : headers.split('\n')) {
        const int seconds = line.mid(line.indexOf(':') + 1).trimmed().toInt();
        if (line.startsWith("x-poll-interval:") || line.startsWith("retry-after:"))
            m_minimum = qMax(m_minimum, seconds);
        if (line.startsWith("link:") && line.contains("rel=\"next\""))
            more = true;
    }

    if (m_expired)
        return emit failed(Timeout);
    if (http == 401 || error.contains("gh auth login") || error.contains("bad credentials"))
        return emit failed(Login);
    if (http == 429 || error.contains("rate limit") || headers.contains("x-ratelimit-remaining: 0")) {
        m_minimum = qMax(m_minimum, 300);
        return emit failed(RateLimit);
    }
    if (http == 403)
        return emit failed(Permission);
    if (code != 0 || status != QProcess::NormalExit || http >= 400)
        return emit failed(Network);
    if (http != 200 || split < 0)
        return emit failed(Invalid);
    consume(output.mid(split + 2), more);
}

void GitHub::consume(const QByteArray &body, bool more) {
    const auto data = QJsonDocument::fromJson(body);
    QJsonArray rows;
    if (m_kind == Entry::Comment) {
        if (!data.isArray())
            return emit failed(Invalid);
        rows = data.array();
    } else {
        const auto search = data.object();
        if (!search.value("items").isArray())
            return emit failed(Invalid);
        if (search.value("incomplete_results").toBool() || search.value("total_count").toInt() > 1000)
            return emit failed(Incomplete);
        rows = search.value("items").toArray();
    }
    for (const auto &value : rows) {
        if (auto parsed = entry(value.toObject(), m_kind))
            m_items.append(*parsed);
    }
    if (more) {
        if (++m_page > 100)
            return emit failed(Incomplete);
        return request();
    }
    if (m_kind != Entry::Comment) {
        m_kind = m_kind == Entry::Review ? Entry::Authored : Entry::Comment;
        m_page = 1;
        return request();
    }

    // A changing inbox can put an item on both sides of a page boundary.
    std::stable_sort(m_items.begin(), m_items.end(), [](const Entry &a, const Entry &b) {
        return a.updated > b.updated;
    });
    QSet<QString> seen;
    m_items.removeIf([&seen](const Entry &row) {
        const auto key = row.identity();
        if (seen.contains(key))
            return true;
        seen.insert(key);
        return false;
    });
    emit received(m_items);
}
