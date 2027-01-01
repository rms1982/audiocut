// audiocut — trim audio quickly, with an optional sample-accurate export.

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QProcess>
#include <QTextStream>
#include <QTimer>
#include <QUrl>

#ifdef Q_OS_WIN
#include <QApplication>
// Keep windows.h from defining min/max macros that break std::min/std::max.
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#endif

#include "backend.h"
#include "ffmpeg.h"
#include "theme.h"
#include "translator.h"

namespace {

#ifdef Q_OS_WIN
using AudiocutApplication = QApplication;
#else
using AudiocutApplication = QGuiApplication;
#endif

#ifdef Q_OS_WIN
void attachConsoleForCli() {
    if (AttachConsole(ATTACH_PARENT_PROCESS) || AllocConsole()) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
    }
}
#endif

QString optionValue(const QStringList &arguments, const QString &name) {
    for (qsizetype i = 2; i < arguments.size(); ++i) {
        if (arguments[i] == name && i + 1 < arguments.size())
            return arguments[i + 1];
        if (arguments[i].startsWith(name + QLatin1Char('=')))
            return arguments[i].mid(name.size() + 1);
    }
    return {};
}

bool hasFlag(const QStringList &arguments, const QString &name) {
    return arguments.contains(name);
}

int cliFailure(const QString &message, bool json) {
    QTextStream error(stderr);
    if (json) {
        const QJsonObject object{{QStringLiteral("ok"), false}, {QStringLiteral("error"), message}};
        error << QJsonDocument(object).toJson(QJsonDocument::Compact) << '\n';
    } else {
        error << message << '\n';
    }
    return 1;
}

void printUsage() {
    QTextStream out(stdout);
    out << QStringLiteral(
        "Usage:\n"
        "  audiocut [open] [FILE]\n"
        "  audiocut check --input FILE [--json]\n"
        "  audiocut export --input FILE --output FILE --start SECONDS --end SECONDS [--precise] [--json]\n\n"
        "Export uses fast stream copy by default. --precise decodes and re-encodes.\n");
}

int runCli(QCoreApplication &app) {
    const QStringList arguments = app.arguments();
    const QString command = arguments.value(1);
    const bool json = hasFlag(arguments, QStringLiteral("--json"));
    const QString input = optionValue(arguments, QStringLiteral("--input"));

    if (input.isEmpty())
        return cliFailure(QStringLiteral("Missing --input FILE."), json);

    const ffmpeg::AudioInfo info = ffmpeg::probe(input);
    if (!info.ok)
        return cliFailure(info.error, json);

    if (command == QStringLiteral("check")) {
        const QJsonObject result{
            {QStringLiteral("ok"), true},
            {QStringLiteral("input"), info.path},
            {QStringLiteral("duration"), info.duration},
            {QStringLiteral("codec"), info.codec},
            {QStringLiteral("sampleRate"), info.sampleRate},
            {QStringLiteral("channels"), info.channels},
        };
        if (json) {
            QTextStream out(stdout);
            out << QJsonDocument(result).toJson(QJsonDocument::Compact) << '\n';
        } else {
            QTextStream out(stdout);
            out << info.path << '\n'
                << QStringLiteral("Duration: %1 s\nCodec: %2\nSample rate: %3 Hz\nChannels: %4\n")
                       .arg(info.duration).arg(info.codec).arg(info.sampleRate).arg(info.channels);
        }
        return 0;
    }

    const QString output = optionValue(arguments, QStringLiteral("--output"));
    const QString startText = optionValue(arguments, QStringLiteral("--start"));
    const QString endText = optionValue(arguments, QStringLiteral("--end"));
    if (output.isEmpty() || startText.isEmpty() || endText.isEmpty())
        return cliFailure(QStringLiteral("Export requires --output, --start and --end."), json);

    bool startOk = false, endOk = false;
    const double start = startText.toDouble(&startOk);
    const double end = endText.toDouble(&endOk);
    if (!startOk || !endOk || start < 0.0 || end <= start || end > info.duration + 0.001)
        return cliFailure(QStringLiteral("The requested range is outside the audio duration."), json);

    const bool precise = hasFlag(arguments, QStringLiteral("--precise"));
    const QString destination = QFileInfo(output).absoluteFilePath();
    QString error;
    if (!ffmpeg::exportFile(info.path, destination, start, end, precise, &error))
        return cliFailure(error, json);

    const QJsonObject result{
        {QStringLiteral("ok"), true},
        {QStringLiteral("output"), destination},
        {QStringLiteral("mode"), precise ? QStringLiteral("precise") : QStringLiteral("copy")},
        {QStringLiteral("start"), start},
        {QStringLiteral("end"), end},
    };
    if (json) {
        QTextStream out(stdout);
        out << QJsonDocument(result).toJson(QJsonDocument::Compact) << '\n';
    } else {
        QTextStream out(stdout);
        out << destination << '\n';
    }
    return 0;
}

} // namespace

int main(int argc, char *argv[]) {
    QStringList arguments;
    for (int i = 1; i < argc; ++i)
        arguments.append(QString::fromLocal8Bit(argv[i]));

    const QString first = arguments.value(0);
#ifdef Q_OS_WIN
    if (first == QStringLiteral("check") || first == QStringLiteral("export")
        || first == QStringLiteral("--help") || first == QStringLiteral("-h")
        || first == QStringLiteral("--version") || first.startsWith(QLatin1Char('-')))
        attachConsoleForCli();
#endif
    if (first == QStringLiteral("check") || first == QStringLiteral("export")) {
        QCoreApplication app(argc, argv);
        return runCli(app);
    }
    if (first == QStringLiteral("--help") || first == QStringLiteral("-h")) {
        QCoreApplication app(argc, argv);
        printUsage();
        return 0;
    }
    if (first == QStringLiteral("--version")) {
        QCoreApplication app(argc, argv);
        QTextStream(stdout) << QStringLiteral("audiocut 0.2.0\n");
        return 0;
    }
    if (first.startsWith(QLatin1Char('-'))) {
        QCoreApplication app(argc, argv);
        return cliFailure(QStringLiteral("Unknown option: %1").arg(first), false);
    }

    AudiocutApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("audiocut"));
    app.setApplicationVersion(QStringLiteral("0.2.0"));
#ifdef Q_OS_WIN
    QIcon windowIcon(QStringLiteral(":/audiocut.ico"));
    if (windowIcon.isNull())
        windowIcon = QIcon(QStringLiteral(":/audiocut.svg"));
    app.setWindowIcon(windowIcon);
#else
    app.setDesktopFileName(QStringLiteral("audiocut"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("audiocut"), QIcon(QStringLiteral(":/audiocut.svg"))));
#endif
#ifdef Q_OS_WIN
    QQuickStyle::setStyle(QStringLiteral("FluentWinUI3"));
#else
    QQuickStyle::setStyle(QStringLiteral("Material"));
#endif

    Translator translator;
    app.installTranslator(&translator);
    Theme theme;
    Backend backend;

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;

    const int fileIndex = first == QStringLiteral("open") ? 1 : 0;
    if (fileIndex < arguments.size()) {
        const QString path = QFileInfo(arguments[fileIndex]).absoluteFilePath();
        backend.load(QUrl::fromLocalFile(path));
    }

#ifdef Q_OS_WIN
    if (!qEnvironmentVariableIsSet("AUDIOCUT_DISABLE_UPDATER")
        && !qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT")) {
        const QString updater = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("updater.ps1"));
        if (QFileInfo::exists(updater)) {
            QTimer::singleShot(2000, &app, [updater]() {
                // Only the bundled script is started. It offers a download
                // link and never installs an update automatically.
                QProcess::startDetached(QStringLiteral("powershell.exe"), {
                    QStringLiteral("-NoProfile"),
                    QStringLiteral("-ExecutionPolicy"), QStringLiteral("RemoteSigned"),
                    QStringLiteral("-WindowStyle"), QStringLiteral("Hidden"),
                    QStringLiteral("-File"), updater,
                    QCoreApplication::applicationVersion(),
                });
            });
        }
    }
#endif

#ifndef Q_OS_WIN
    // `omarchy agent look app` uses these variables to render and drive the
    // real window offscreen without changing the user's desktop.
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
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS")
            ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }
#endif

    return app.exec();
}
