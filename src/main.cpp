// prbell — watch GitHub reviews, open pull requests and unread comments.

#include <LayerShellQt/Window>
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <memory>

#include "backend.h"
#include "paneldismissal.h"
#include "theme.h"
#include "translator.h"
#include "tray.h"

int main(int argc, char *argv[]) {
    for (int i = 1; i < argc; ++i) {
        const QByteArray arg(argv[i]);
        if (arg == "--help" || arg == "-h" || arg == "--version" || arg == "-v")
            qputenv("QT_QPA_PLATFORM", "offscreen");
    }
    QGuiApplication::setDesktopFileName("prbell");
    QGuiApplication app(argc, argv);
    app.setApplicationName("prbell");
    app.setApplicationVersion("0.2.0");

    app.setWindowIcon(QIcon::fromTheme("prbell", QIcon(":/prbell.svg")));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({"background", QObject::tr("Start in the system tray.")});
    parser.process(app);
    const bool preview = !qEnvironmentVariableIsEmpty("OMARCHY_LOOK_SCREENSHOT");
    const bool background = parser.isSet("background") && !preview;
    if (!preview && !Tray::claimInstance(background))
        return 0;

    Theme theme;
    GitHub github;
    const auto previewDir = preview ? std::make_unique<QTemporaryDir>() : nullptr;
    Backend backend(github, preview ? previewDir->filePath("preview.ini") : QString());
    QObject::connect(&translator, &Translator::changed, &backend, &Backend::stateChanged);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (!window)
        return 1;

    std::unique_ptr<Tray> tray;
    if (preview) {
        window->show();
    } else {
        // Set the surface role before the first show. A zero exclusive zone keeps
        // the panel below the bar without reserving any space in the workspace.
        if (app.platformName().startsWith("wayland")) {
            using Layer = LayerShellQt::Window;
            auto *layer = Layer::get(window);
            layer->setScope("prbell");
            layer->setLayer(Layer::LayerOverlay);
            layer->setAnchors(Layer::Anchors{Layer::AnchorTop, Layer::AnchorRight});
            layer->setWantsToBeOnActiveScreen(true);
            layer->setExclusiveZone(0);
            layer->setMargins(QMargins(0, 10, 12, 0));
            layer->setKeyboardInteractivity(Layer::KeyboardInteractivityOnDemand);
            layer->setActivateOnShow(true);
            installPanelDismissal(*window);
        }
        app.setQuitOnLastWindowClosed(false);
        QObject::connect(&backend, &Backend::stateChanged, &app, [&backend] {
            QGuiApplication::setQuitOnLastWindowClosed(!backend.trayAvailable());
        });
        tray = std::make_unique<Tray>(backend, theme, *window);
        if (!background)
            tray->ShowPanel();
    }
    QTimer::singleShot(0, &backend, &Backend::refresh);

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
