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
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <cmath>

#include "backend.h"
#include "ffmpeg.h"
#include "filepicker.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

#ifndef Q_OS_WIN
int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}
#endif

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

QPoint itemCenter(QQuickWindow *window, QQuickItem *item) {
    return item->mapToItem(window->contentItem(),
        QPointF(item->width() / 2.0, item->height() / 2.0)).toPoint();
}

void clickItem(QQuickWindow *window, QQuickItem *item,
               Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    QTest::mouseClick(window, Qt::LeftButton, modifiers, itemCenter(window, item));
}

void dragItem(QQuickWindow *window, QQuickItem *item, const QPoint &delta) {
    const QPoint from = itemCenter(window, item);
    const QPoint to = from + delta;
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
    // QTest::mouseMove() sends NoButton; keep LeftButton in the move event so
    // QQuickMouseArea receives a real drag rather than a hover transition.
    QTest::mouseEvent(QTest::MouseMove, window, Qt::LeftButton, Qt::NoModifier, to);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, to);
}

#ifndef Q_OS_WIN
// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}
#endif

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

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeWav(const QString &path, double seconds = 2.0, int sampleRate = 8000) {
    const int sampleCount = static_cast<int>(std::llround(seconds * sampleRate));
    const quint32 dataSize = static_cast<quint32>(sampleCount * 2);
    QByteArray data;
    data.reserve(44 + dataSize);
    auto u16 = [&data](quint16 value) {
        data.append(static_cast<char>(value & 0xff));
        data.append(static_cast<char>((value >> 8) & 0xff));
    };
    auto u32 = [&data](quint32 value) {
        for (int shift = 0; shift < 32; shift += 8)
            data.append(static_cast<char>((value >> shift) & 0xff));
    };

    data.append("RIFF");
    u32(36 + dataSize);
    data.append("WAVEfmt ");
    u32(16);
    u16(1); // PCM
    u16(1); // mono
    u32(static_cast<quint32>(sampleRate));
    u32(static_cast<quint32>(sampleRate * 2));
    u16(2);
    u16(16);
    data.append("data");
    u32(dataSize);
    constexpr double pi = 3.14159265358979323846;
    for (int i = 0; i < sampleCount; ++i) {
        const auto sample = static_cast<qint16>(std::lround(
            std::sin(2.0 * pi * 440.0 * i / sampleRate) * 12000.0));
        u16(static_cast<quint16>(sample));
    }
    return write(path, data);
}

class FakeFilePicker : public FilePicker {
public:
    using FilePicker::FilePicker;

    void openAudio() override {
        ++openCalls;
        if (!openUrl.isEmpty())
            emit openSelected(openUrl);
    }

    void exportAudio(const QUrl &suggestedUrl) override {
        ++exportCalls;
        suggested = suggestedUrl;
        if (!exportUrl.isEmpty())
            emit exportSelected(exportUrl);
    }

    int openCalls = 0;
    int exportCalls = 0;
    QUrl openUrl;
    QUrl exportUrl;
    QUrl suggested;
};

} // namespace

class AudiocutTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
#ifdef Q_OS_WIN
        QQuickStyle::setStyle("FluentWinUI3");
#else
        QQuickStyle::setStyle("Material");
#endif
    }

    void probeReadsAudioAndWaveform() {
        QTemporaryDir dir;
        const QString input = dir.filePath("input.wav");
        QVERIFY(writeWav(input));

        const ffmpeg::AudioInfo info = ffmpeg::inspect(input, 80);
        QVERIFY2(info.ok, qPrintable(info.error));
        QCOMPARE(info.codec, QString("pcm_s16le"));
        QVERIFY(qAbs(info.duration - 2.0) < 0.001);
        QCOMPARE(info.sampleRate, 8000);
        QCOMPARE(info.channels, 1);
        QCOMPARE(info.peaks.size(), 80);
        float maximum = 0.0f;
        for (const float peak : info.peaks)
            maximum = std::max(maximum, peak);
        QVERIFY(maximum > 0.1f);
    }

    void trimArgsSeparateFastAndPrecise() {
        const QStringList fast = ffmpeg::trimArgs("input.mp3", "output.mp3", 0.25, 1.25, false);
        const int codec = fast.indexOf(QStringLiteral("-c:a"));
        QVERIFY(codec >= 0);
        QCOMPARE(fast.value(codec + 1), QString("copy"));
        QVERIFY(fast.contains(QStringLiteral("-ss")));
        QVERIFY(!fast.contains(QStringLiteral("-af")));

        const QStringList precise = ffmpeg::trimArgs("input.mp3", "output.mp3", 0.25, 1.25, true);
        QVERIFY(!precise.contains(QStringLiteral("copy")));
        QVERIFY(precise.contains(QStringLiteral("-af")));
        QVERIFY(precise.join(' ').contains(QStringLiteral("atrim=start=0.250000:end=1.250000")));
    }

    void exportPreservesOriginalAndSupportsBothModes() {
        QTemporaryDir dir;
        const QString input = dir.filePath("input.wav");
        const QString fastPath = dir.filePath("fast.wav");
        const QString precisePath = dir.filePath("precise.wav");
        QVERIFY(writeWav(input));
        const QByteArray original = readFile(input);

        QString error;
        QVERIFY2(ffmpeg::exportFile(input, fastPath, 0.25, 1.25, false, &error), qPrintable(error));
        const ffmpeg::AudioInfo fast = ffmpeg::probe(fastPath);
        QVERIFY2(fast.ok, qPrintable(fast.error));
        QCOMPARE(fast.codec, QString("pcm_s16le"));
        QVERIFY(qAbs(fast.duration - 1.0) < 0.15);
        QCOMPARE(readFile(input), original);

        QVERIFY2(ffmpeg::exportFile(input, precisePath, 0.25, 1.25, true, &error), qPrintable(error));
        const ffmpeg::AudioInfo precise = ffmpeg::probe(precisePath);
        QVERIFY2(precise.ok, qPrintable(precise.error));
        QVERIFY(qAbs(precise.duration - 1.0) < 0.02);
        QCOMPARE(readFile(input), original);

        QVERIFY(!ffmpeg::exportFile(input, input, 0.25, 1.25, false, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(readFile(input), original);
    }

    void backendSelectionHistoryAndExport() {
        QTemporaryDir dir;
        const QString input = dir.filePath("input.wav");
        const QString output = dir.filePath("output.wav");
        QVERIFY(writeWav(input));
        auto *picker = new FakeFilePicker();
        Backend backend(picker, false);

        QVERIFY(backend.load(QUrl::fromLocalFile(input)));
        QTRY_VERIFY_WITH_TIMEOUT(backend.hasAudio(), 10000);
        QVERIFY(!backend.precise());
        QVERIFY(!backend.dirty());

        backend.setSelection(0.25, 1.25);
        QVERIFY(backend.dirty());
        QVERIFY(qAbs(backend.selectionStart() - 0.25) < 0.0001);
        QVERIFY(qAbs(backend.selectionEnd() - 1.25) < 0.0001);
        backend.undo();
        QVERIFY(qAbs(backend.selectionStart()) < 0.0001);
        QVERIFY(qAbs(backend.selectionEnd() - 2.0) < 0.0001);
        backend.redo();
        QVERIFY(qAbs(backend.selectionStart() - 0.25) < 0.0001);
        QVERIFY(qAbs(backend.selectionEnd() - 1.25) < 0.0001);

        picker->exportUrl = QUrl::fromLocalFile(output);
        QSignalSpy failures(&backend, &Backend::exportFailed);
        backend.exportDialog();
        QCOMPARE(picker->exportCalls, 1);
        QVERIFY(picker->suggested.toLocalFile().endsWith("_trimmed.wav"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 15000);
        QVERIFY2(failures.isEmpty(), qPrintable(backend.status()));
        QVERIFY(QFileInfo::exists(output));
        QVERIFY(!backend.dirty());
        const ffmpeg::AudioInfo exported = ffmpeg::probe(output);
        QVERIFY2(exported.ok, qPrintable(exported.error));
        QCOMPARE(exported.codec, QString("pcm_s16le"));

        backend.setPrecise(true);
        QVERIFY(backend.precise());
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

#ifndef Q_OS_WIN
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
#endif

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

    void translatorNormalizesLocaleCodes() {
        QCOMPARE(Translator::normalizeLanguageCode(" es_ES "), QString("es-ES"));
        QCOMPARE(Translator::normalizeLanguageCode("pt_BR"), QString("pt-BR"));

        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "es_ES\n"));
        QVERIFY(write(dir.path() + "/es.json", R"({"Save": "Guardar"})"));
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("es-ES"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Guardar"));
    }

#ifdef Q_OS_WIN
    void translatorUsesSystemUiLanguage() {
        Translator translator;
        QVERIFY(!translator.language().contains(QLatin1Char('_')));
        QVERIFY(!translator.isEmpty());
    }
#endif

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
        auto *picker = new FakeFilePicker();
        Backend backend(picker, false);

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
#ifdef Q_OS_WIN
        QCOMPARE(QQuickStyle::name(), QStringLiteral("FluentWinUI3"));
#else
        QCOMPARE(QQuickStyle::name(), QStringLiteral("Material"));
#endif
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        QVERIFY(item(window->contentItem(), "emptyOpenButton"));
        auto *waveform = item(window->contentItem(), "waveform");
        QVERIFY(waveform);
        QVERIFY(!waveform->isVisible());
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        const QString input = dir.filePath("window.wav");
        QVERIFY(writeWav(input));
        QVERIFY(backend.load(QUrl::fromLocalFile(input)));
        QTRY_VERIFY_WITH_TIMEOUT(backend.hasAudio(), 10000);
        QTRY_VERIFY(waveform->isVisible());

        backend.seek(0.5);
        QTest::keyClick(window, 'i');
        QTRY_VERIFY(qAbs(backend.selectionStart() - 0.5) < 0.0001);
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_VERIFY(qAbs(backend.position() - 1.5) < 0.0001);
        QTest::keyClick(window, 'o');
        QTRY_VERIFY(qAbs(backend.selectionEnd() - 1.5) < 0.0001);
        QVERIFY(backend.dirty());

        QTest::keyClick(window, 'z');
        QTRY_VERIFY(window->property("zoomed").toBool());
        QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
        QTRY_VERIFY(backend.selectionEnd() > 1.9);

        auto *precise = item(window->contentItem(), "preciseCheck");
        QVERIFY(precise);
        QVERIFY(!precise->property("checked").toBool());
        backend.setPrecise(true);
        QTRY_VERIFY(precise->property("checked").toBool());

        // Transport jumps are exactly one second, including with Shift held.
        backend.setSelection(0, backend.duration());
        backend.seek(0.25);
        auto *stepForward = item(window->contentItem(), "stepForwardButton");
        auto *stepBack = item(window->contentItem(), "stepBackButton");
        QVERIFY(stepForward);
        QVERIFY(stepBack);
        auto *stepContent = stepForward->property("contentItem").value<QQuickItem *>();
        QVERIFY(stepContent);
        QCOMPARE(stepContent->property("text").toString(), QString("+1 s"));
        QVERIFY(stepContent->width() >= 30);
        clickItem(window, stepForward);
        QTRY_VERIFY(qAbs(backend.position() - 1.25) < 0.0001);
        clickItem(window, stepBack);
        QTRY_VERIFY(qAbs(backend.position() - 0.25) < 0.0001);
        clickItem(window, stepForward, Qt::ShiftModifier);
        QTRY_VERIFY(qAbs(backend.position() - 1.25) < 0.0001);
        auto *positionLabel = item(window->contentItem(), "positionLabel");
        QVERIFY(positionLabel);
        QVERIFY(positionLabel->property("text").toString().contains("0:01.25"));

        backend.setSelection(0.5, 1.5);
        auto *goStart = item(window->contentItem(), "goStartButton");
        auto *goEnd = item(window->contentItem(), "goEndButton");
        QVERIFY(goStart);
        QVERIFY(goEnd);
        clickItem(window, goStart);
        QTRY_VERIFY(qAbs(backend.position() - 0.5) < 0.0001);
        clickItem(window, goEnd);
        QTRY_VERIFY(qAbs(backend.position() - 1.5) < 0.0001);
        QTest::keyClick(window, Qt::Key_Home);
        QTRY_VERIFY(qAbs(backend.position() - 0.5) < 0.0001);
        QTest::keyClick(window, Qt::Key_End);
        QTRY_VERIFY(qAbs(backend.position() - 1.5) < 0.0001);

        // Each cut edge has its own coarse/fine nudge and mark button.
        backend.setSelection(0.5, 1.5);
        auto *startUp = item(window->contentItem(), "startUpButton");
        auto *endDown = item(window->contentItem(), "endDownButton");
        QVERIFY(startUp);
        QVERIFY(endDown);
        clickItem(window, startUp);
        QTRY_VERIFY(qAbs(backend.selectionStart() - 0.6) < 0.0001);
        clickItem(window, startUp, Qt::ShiftModifier);
        QTRY_VERIFY(qAbs(backend.selectionStart() - 0.61) < 0.0001);
        clickItem(window, endDown);
        QTRY_VERIFY(qAbs(backend.selectionEnd() - 1.4) < 0.0001);
        clickItem(window, endDown, Qt::ShiftModifier);
        QTRY_VERIFY(qAbs(backend.selectionEnd() - 1.39) < 0.0001);
        auto *startValue = item(window->contentItem(), "startValueLabel");
        auto *endValue = item(window->contentItem(), "endValueLabel");
        QVERIFY(startValue);
        QVERIFY(endValue);
        QVERIFY(startValue->property("text").toString().contains("0:00.61"));
        QVERIFY(endValue->property("text").toString().contains("0:01.39"));

        backend.seek(0.75);
        auto *markStart = item(window->contentItem(), "markStartButton");
        QVERIFY(markStart);
        clickItem(window, markStart);
        QTRY_VERIFY(qAbs(backend.selectionStart() - 0.75) < 0.0001);
        backend.seek(1.25);
        auto *markEnd = item(window->contentItem(), "markEndButton");
        QVERIFY(markEnd);
        clickItem(window, markEnd);
        QTRY_VERIFY(qAbs(backend.selectionEnd() - 1.25) < 0.0001);

        // The visible IN/OUT handles drag the actual selection edges.
        backend.setSelection(0.5, 1.5);
        auto *startHandle = item(window->contentItem(), "startHandle");
        auto *endHandle = item(window->contentItem(), "endHandle");
        QVERIFY(startHandle);
        QVERIFY(endHandle);
        QVERIFY(startHandle->isVisible());
        QVERIFY(endHandle->isVisible());

        // At the initial full-file selection both handles are clamped inside
        // the viewport, but their hit areas still follow the actual edges.
        backend.setSelection(0, backend.duration());
        QTest::qWait(30);
        dragItem(window, startHandle, QPoint(80, 0));
        QTRY_VERIFY(backend.selectionStart() > 0.01);
        backend.setSelection(0, backend.duration());
        QTest::qWait(30);
        dragItem(window, endHandle, QPoint(-80, 0));
        QTRY_VERIFY(backend.selectionEnd() < backend.duration() - 0.01);

        backend.setSelection(0.5, 1.5);
        QTest::qWait(30);
        const double oldStart = backend.selectionStart();
        dragItem(window, startHandle, QPoint(100, 0));
        QTRY_VERIFY(backend.selectionStart() > oldStart + 0.02);
        const double oldEnd = backend.selectionEnd();
        dragItem(window, endHandle, QPoint(-100, 0));
        QTRY_VERIFY(backend.selectionEnd() < oldEnd - 0.02);

        // Confirmation dialogs are fully keyboard operable and default to the
        // non-destructive choice. The fake picker keeps open confirmations safe.
        auto *quitDialog = window->findChild<QObject *>("quitDialog");
        auto *openConfirm = window->findChild<QObject *>("openConfirm");
        QVERIFY(quitDialog);
        QVERIFY(openConfirm);
        QVERIFY(backend.dirty());

        QTest::keyClick(window, 'q');
        QTRY_VERIFY(quitDialog->property("opened").toBool());
        auto *quitCancel = quitDialog->findChild<QObject *>("quitDialogCancel");
        auto *quitAccept = quitDialog->findChild<QObject *>("quitDialogAccept");
        QVERIFY(quitCancel);
        QVERIFY(quitAccept);
        QTRY_VERIFY(quitCancel->property("activeFocus").toBool());
        QVERIFY(quitCancel->property("highlighted").toBool());
        QVERIFY(!quitAccept->property("highlighted").toBool());
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!quitDialog->property("opened").toBool());
        QTRY_VERIFY(!quitDialog->property("visible").toBool());
        QVERIFY(window->isVisible());
        QVERIFY(backend.dirty());

        QTest::keyClick(window, 'q');
        QTRY_VERIFY(quitDialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(quitAccept->property("activeFocus").toBool());
        QVERIFY(quitAccept->property("highlighted").toBool());
        QVERIFY(!quitCancel->property("highlighted").toBool());
        QTest::keyClick(window, Qt::Key_Left);
        QTRY_VERIFY(quitCancel->property("activeFocus").toBool());
        QVERIFY(quitCancel->property("highlighted").toBool());
        QVERIFY(!quitAccept->property("highlighted").toBool());
        QTest::keyClick(window, Qt::Key_Right);
        QTRY_VERIFY(quitAccept->property("activeFocus").toBool());
        QVERIFY(quitAccept->property("highlighted").toBool());
        QVERIFY(!quitCancel->property("highlighted").toBool());
        QTest::keyClick(window, 'k');
        QTRY_VERIFY(!quitDialog->property("opened").toBool());
        QTRY_VERIFY(!quitDialog->property("visible").toBool());
        QVERIFY(window->isVisible());

        QTest::keyClick(window, 'q');
        QTRY_VERIFY(quitDialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!quitDialog->property("opened").toBool());
        QTRY_VERIFY(!quitDialog->property("visible").toBool());
        QVERIFY(window->isVisible());

        QTest::keyClick(window, 'q');
        QTRY_VERIFY(quitDialog->property("opened").toBool());
        auto *quitCancelItem = qobject_cast<QQuickItem *>(quitCancel);
        QVERIFY(quitCancelItem);
        clickItem(window, quitCancelItem);
        QTRY_VERIFY(!quitDialog->property("opened").toBool());
        QTRY_VERIFY(!quitDialog->property("visible").toBool());
        QVERIFY(window->isVisible());

        const int openCalls = picker->openCalls;
        QTest::keyClick(window, 'o', Qt::ControlModifier);
        QTRY_VERIFY(openConfirm->property("opened").toBool());
        auto *openCancel = openConfirm->findChild<QObject *>("openConfirmCancel");
        auto *openAccept = openConfirm->findChild<QObject *>("openConfirmAccept");
        QVERIFY(openCancel);
        QVERIFY(openAccept);
        QTRY_VERIFY(openCancel->property("activeFocus").toBool());
        QTest::keyClick(window, 'k');
        QTRY_VERIFY(!openConfirm->property("opened").toBool());
        QTRY_VERIFY(!openConfirm->property("visible").toBool());
        QCOMPARE(picker->openCalls, openCalls);

        QTest::keyClick(window, 'o', Qt::ControlModifier);
        QTRY_VERIFY(openConfirm->property("opened").toBool());
        QTest::keyClick(window, 'o');
        QTRY_VERIFY(!openConfirm->property("opened").toBool());
        QTRY_VERIFY(!openConfirm->property("visible").toBool());
        QCOMPARE(picker->openCalls, openCalls + 1);
        QVERIFY(window->isVisible());

        // Confirming quit is intentionally last: it closes the real window.
        QTest::keyClick(window, 'q');
        QTRY_VERIFY(quitDialog->property("opened").toBool());
        QTest::keyClick(window, 'q');
        QTRY_VERIFY(window->property("quitting").toBool());
        QTRY_VERIFY(!window->isVisible());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(AudiocutTests)
#include "audiocut_tests.moc"
