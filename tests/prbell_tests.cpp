#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class PrBellTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void separatesReviewsAuthoredAndUnreadThreads() {
        QTemporaryDir dir;
        GitHub github(QFINDTESTDATA("fixtures/gh"));
        Backend backend(github, dir.filePath("settings.ini"));
        QSignalSpy announcements(&backend, &Backend::newItems);
        backend.refresh();
        QVERIFY(backend.busy());
        QTRY_VERIFY(!backend.busy());
        QVERIFY2(backend.ready(), qPrintable(backend.error()));
        QCOMPARE(backend.reviews().size(), 5);
        QCOMPARE(backend.authored().size(), 2);
        QCOMPARE(backend.comments().size(), 2);
        QCOMPARE(backend.comments().at(0).toMap()["url"].toUrl(),
                 QUrl("https://github.com/orbit/desktop/pull/471#discussion_r7081"));
        QCOMPARE(backend.comments().at(1).toMap()["url"].toUrl(),
                 QUrl("https://github.com/atlas/site/issues/84#issuecomment-963"));
        QCOMPARE(announcements.size(), 1);
        QCOMPARE(announcements.first(), QVariantList({5, 2, 2}));
        QCOMPARE(backend.checked().secsTo(backend.nextCheck()), 300);
        QVERIFY(!backend.canRefresh());
    }

    void followsPagesAndPreventsOverlappingPolls() {
        QTemporaryDir dir;
        const QString command = dir.filePath("gh");
        QVERIFY(QFile::copy(QFINDTESTDATA("fixtures/gh"), command));
        QVERIFY(write(command + ".mode", "pages"));
        GitHub github(command);
        Backend backend(github, dir.filePath("settings.ini"));
        backend.refresh();
        backend.refresh();
        QTRY_VERIFY(!backend.busy());
        QCOMPARE(backend.comments().size(), 3);
        backend.refresh();
        QVERIFY(!backend.busy());
        QCOMPARE(lines(command + ".calls"), 4);
    }

    void newCommentAlertsButRepeatedPollIsQuiet() {
        QTemporaryDir dir;
        GitHub github;
        Backend backend(github, dir.filePath("settings.ini"));
        QSignalSpy notifications(&backend, &Backend::newItems);
        Entry row{Entry::Comment, "test/app", "42", "Example", QUrl("https://github.com/test/app/issues/42#issuecomment-1"), {}};
        github.received({row});
        QCOMPARE(notifications.size(), 1);
        row.updated = QDateTime::currentDateTime();
        github.received({row});
        QCOMPARE(notifications.size(), 1);
        row.url.setFragment("issuecomment-2");
        github.received({row});
        QCOMPARE(notifications.size(), 2);
        QCOMPARE(notifications.last(), QVariantList({0, 0, 1}));
        backend.setAlerts(false);
        row.url.setFragment("issuecomment-3");
        github.received({row});
        backend.setAlerts(true);
        github.received({row});
        QCOMPARE(notifications.size(), 2);
        github.received({});
        QCOMPARE(backend.total(), 0);
    }

    void preferencesSurviveRestartAndReschedule() {
        QTemporaryDir dir;
        GitHub github;
        const QString path = dir.filePath("settings.ini");
        {
            Backend backend(github, path);
            github.received({});
            backend.setMinutes(12);
            backend.setMinutes(0);
            backend.setMinutes(1441);
            backend.setAlerts(false);
            QCOMPARE(backend.checked().secsTo(backend.nextCheck()), 720);
        }
        Backend restored(github, path);
        QCOMPARE(restored.minutes(), 12);
        QVERIFY(!restored.alerts());
    }

    void keepsLastGoodResultsOnFailure() {
        QTemporaryDir dir;
        const QString command = dir.filePath("gh");
        QVERIFY(QFile::copy(QFINDTESTDATA("fixtures/gh"), command));
        GitHub github(command);
        Backend backend(github, dir.filePath("settings.ini"));
        backend.refresh();
        QTRY_VERIFY(backend.ready());
        const auto before = backend.checked();
        for (const auto &mode : {"auth", "bad", "limited"}) {
            QVERIFY(write(command + ".mode", mode));
            QSignalSpy failure(&github, &GitHub::failed);
            github.fetch();
            QTRY_COMPARE(failure.size(), 1);
            QVERIFY(!backend.error().isEmpty());
            QCOMPARE(backend.checked(), before);
            QCOMPARE(backend.total(), 9);
        }
        QVERIFY(backend.checked().secsTo(backend.nextCheck()) >= 480);
    }

    void missingCliIsReported() {
        QTemporaryDir dir;
        GitHub github(dir.filePath("missing"));
        Backend backend(github, dir.filePath("settings.ini"));
        backend.refresh();
        QTRY_VERIFY(!backend.busy());
        QVERIFY(!backend.ready());
        QVERIFY(backend.error().contains("GitHub CLI"));
    }

    void panelFollowsOmarchyTextSize() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkdir("theme"));
        Theme theme(dir.path());
        QCOMPARE(theme.textSize(), 12);
        const auto config = dir.filePath("theme/shell.toml");
        QVERIFY(write(config, "[font]\nbase-size=16\n"));
        QTRY_COMPARE(theme.textSize(), 16);
        QVERIFY(write(config, "[font]\nbase-size=13\n"));
        QTRY_COMPARE(theme.textSize(), 13);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        GitHub github(QFINDTESTDATA("fixtures/gh"));
        Backend backend(github, dir.filePath("settings.ini"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        auto showPanel = [window] {
            window->show();
            QVERIFY(QTest::qWaitForWindowExposed(window));
            window->requestActivate();
            QVERIFY(QTest::qWaitForWindowActive(window));
        };
        QVERIFY(!window->isVisible());
        QVERIFY(window->flags().testFlag(Qt::FramelessWindowHint));
        showPanel();

        auto *list = item(window->contentItem(), "inbox");
        QVERIFY(list);
        QTest::keyClick(window, Qt::Key_R);
        QTRY_VERIFY(backend.ready());
        QTRY_COMPARE(list->property("count").toInt(), 5);
        QCOMPARE(item(window->contentItem(), "count0")->property("text").toString(), "5");
        const int fullHeight = window->height();
        QTest::keyClick(window, Qt::Key_2);
        QTRY_VERIFY(window->height() < fullHeight);
        QCOMPARE(window->property("section").toInt(), 1);
        QCOMPARE(list->property("count").toInt(), 2);
        QTest::keyClick(window, Qt::Key_Down);
        QCOMPARE(list->property("currentIndex").toInt(), 1);
        auto click = [window](const QString &name) {
            auto *target = item(window->contentItem(), name);
            QVERIFY(target);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              target->mapToScene(target->boundingRect().center()).toPoint());
        };
        click("tab2");
        QCOMPARE(window->property("section").toInt(), 2);
        QCOMPARE(list->property("currentIndex").toInt(), 0);
        // Isolate the opener so even a failed test cannot launch a real browser.
        const auto path = qgetenv("PATH");
        const auto restorePath = qScopeGuard([path] { qputenv("PATH", path); });
        QVERIFY(qputenv("PATH", dir.path().toLocal8Bit()));
        click("row0");
        QVERIFY(window->isVisible());
        QCOMPARE(backend.error(), "Could not open your browser.");

        const QString opener = dir.filePath("xdg-open");
        QVERIFY(write(opener, "#!/bin/sh\n[ \"$#\" = 1 ] || exit 1\nprintf '%s\\n' \"$1\" >> \"$0.urls\"\n"));
        QVERIFY(QFile::setPermissions(opener, QFile::ReadOwner | QFile::ExeOwner));
        QStringList expected;
        auto checkOpened = [&](const QString &url) {
            expected << url;
            QTRY_COMPARE(lines(opener + ".urls"), expected.size());
            QFile log(opener + ".urls");
            QVERIFY(log.open(QIODevice::ReadOnly));
            QCOMPARE(QString::fromUtf8(log.readAll()).split('\n', Qt::SkipEmptyParts), expected);
            QVERIFY(backend.error().isEmpty());
            QVERIFY(!window->isVisible());
            showPanel();
        };
        QTest::keyClick(window, Qt::Key_Space);
        checkOpened("https://github.com/orbit/desktop/pull/471#discussion_r7081");
        QCOMPARE(window->property("section").toInt(), 2);
        QTRY_VERIFY(item(window->contentItem(), "row1"));
        click("row1");
        checkOpened("https://github.com/atlas/site/issues/84#issuecomment-963");
        click("tab1");
        click("row1");
        checkOpened("https://github.com/atlas/site/pull/86");
        click("tab0");
        click("row2");
        checkOpened("https://github.com/atlas/docs/pull/102");
        QVERIFY(!backend.openItem(QUrl("https://other.invalid/example")));
        QCOMPARE(lines(opener + ".urls"), expected.size());

        const auto *settings = window->findChild<QObject *>("settings");
        QVERIFY(settings);
        QTest::keyClick(window, Qt::Key_S);
        QTRY_VERIFY(settings->property("opened").toBool());
        auto *interval = item(window->contentItem(), "interval");
        QVERIFY(interval);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          interval->mapToScene(QPointF(interval->width() - 22, interval->height()/2)).toPoint());
        QTRY_COMPARE(backend.minutes(), 6);
        click("alerts");
        QTRY_VERIFY(!backend.alerts());
        click("done");
        QTRY_VERIFY(!settings->property("visible").toBool());

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!window->isVisible());
        showPanel();
        click("hide");
        QVERIFY(!window->isVisible());
        showPanel();
        // The pointer can focus another window while crossing the gap
        // between the bar and the panel, before it reaches the first row.
        QQuickWindow other;
        other.resize(40, 40);
        other.show();
        other.requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(&other));
        QVERIFY(!window->isActive());
        QVERIFY(window->isVisible());
        other.hide();
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        click("tab0");
        QCOMPARE(window->property("section").toInt(), 0);
        QVERIFY(window->isVisible());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!window->isVisible());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(PrBellTests)
#include "prbell_tests.moc"
