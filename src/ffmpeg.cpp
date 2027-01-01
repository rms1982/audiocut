#include "ffmpeg.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifdef Q_OS_WIN
// Keep windows.h from defining min/max macros that break std::min/std::max.
#define NOMINMAX
#include <windows.h>
#endif

namespace ffmpeg {
namespace {

constexpr int kProbeTimeoutMs = 15000;
constexpr int kWaveformTimeoutMs = 120000;
constexpr int kExportTimeoutMs = 600000;
constexpr int kWaveformSampleRate = 2000;

bool finiteNumber(const QJsonValue &value, double *result) {
    bool ok = false;
    double number = 0.0;
    if (value.isDouble()) {
        number = value.toDouble();
        ok = true;
    } else if (value.isString()) {
        number = value.toString().toDouble(&ok);
    }
    if (!ok || !std::isfinite(number))
        return false;
    *result = number;
    return true;
}

QString processError(const QByteArray &stderrData, const QString &fallback) {
    const QString message = QString::fromUtf8(stderrData).trimmed();
    return message.isEmpty() ? fallback : message;
}

QString seconds(double value) {
    return QString::number(value, 'f', 6);
}

bool samePath(const QString &a, const QString &b) {
#ifdef Q_OS_WIN
    return QString::compare(a, b, Qt::CaseInsensitive) == 0;
#else
    return a == b;
#endif
}

} // namespace

QString toolPath(const QString &tool) {
#ifdef Q_OS_WIN
    // The Windows installer bundles FFmpeg beside the application. Prefer that
    // copy so a different system FFmpeg cannot change export behavior.
    const QString bundled = QDir(QCoreApplication::applicationDirPath()).filePath(tool + QStringLiteral(".exe"));
    if (QFileInfo(bundled).isFile())
        return bundled;
#endif
    const QString systemTool = QStandardPaths::findExecutable(tool);
    if (!systemTool.isEmpty())
        return systemTool;
#ifdef Q_OS_WIN
    return QStandardPaths::findExecutable(tool + QStringLiteral(".exe"));
#else
    return systemTool;
#endif
}

AudioInfo probe(const QString &path) {
    AudioInfo info;
    info.path = path;

    const QString ffprobe = toolPath(QStringLiteral("ffprobe"));
    if (ffprobe.isEmpty()) {
        info.error = QObject::tr("ffprobe was not found on PATH. Install ffmpeg.");
        return info;
    }

    QProcess process;
    process.start(ffprobe, {
        QStringLiteral("-v"), QStringLiteral("error"),
        QStringLiteral("-print_format"), QStringLiteral("json"),
        QStringLiteral("-show_format"), QStringLiteral("-show_streams"), path,
    });
    if (!process.waitForStarted(5000)) {
        info.error = process.errorString();
        return info;
    }
    if (!process.waitForFinished(kProbeTimeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        info.error = QObject::tr("ffprobe timed out reading this file.");
        return info;
    }

    const QByteArray output = process.readAllStandardOutput();
    const QByteArray errors = process.readAllStandardError();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        info.error = processError(errors, QObject::tr("ffprobe could not read this file."));
        return info;
    }

    QJsonParseError parseError {};
    const QJsonDocument document = QJsonDocument::fromJson(output, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        info.error = QObject::tr("ffprobe returned invalid metadata.");
        return info;
    }

    const QJsonObject root = document.object();
    QJsonObject audio;
    for (const QJsonValue &value : root.value(QStringLiteral("streams")).toArray()) {
        const QJsonObject candidate = value.toObject();
        if (candidate.value(QStringLiteral("codec_type")).toString() == QStringLiteral("audio")) {
            audio = candidate;
            break;
        }
    }
    if (audio.isEmpty()) {
        info.error = QObject::tr("No audio stream was found in this file.");
        return info;
    }

    info.codec = audio.value(QStringLiteral("codec_name")).toString();
    info.sampleRate = audio.value(QStringLiteral("sample_rate")).toString().toInt();
    info.channels = audio.value(QStringLiteral("channels")).toInt();
    if (!finiteNumber(audio.value(QStringLiteral("duration")), &info.duration))
        finiteNumber(root.value(QStringLiteral("format")).toObject().value(QStringLiteral("duration")),
                     &info.duration);

    if (info.duration <= 0.0) {
        info.error = QObject::tr("The audio duration is missing or invalid.");
        return info;
    }

    info.ok = true;
    return info;
}

QList<float> waveform(const QString &path, double duration, int peakCount, QString *error) {
    QList<float> peaks;
    if (error)
        error->clear();
    if (peakCount <= 0 || duration <= 0.0)
        return peaks;

    const QString ffmpegBin = toolPath(QStringLiteral("ffmpeg"));
    if (ffmpegBin.isEmpty()) {
        if (error)
            *error = QObject::tr("ffmpeg was not found on PATH. Install ffmpeg.");
        return peaks;
    }

    // 2 kHz mono signed 16-bit PCM is enough for a picture of the envelope and
    // keeps even long files modest: about 14 MB of PCM per hour.
    QProcess process;
    process.start(ffmpegBin, {
        QStringLiteral("-nostdin"), QStringLiteral("-v"), QStringLiteral("error"),
        QStringLiteral("-i"), path, QStringLiteral("-map"), QStringLiteral("0:a:0"),
        QStringLiteral("-ac"), QStringLiteral("1"),
        QStringLiteral("-ar"), QString::number(kWaveformSampleRate),
        QStringLiteral("-f"), QStringLiteral("s16le"), QStringLiteral("pipe:1"),
    });
    if (!process.waitForStarted(5000)) {
        if (error)
            *error = process.errorString();
        return peaks;
    }
    if (!process.waitForFinished(kWaveformTimeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        if (error)
            *error = QObject::tr("ffmpeg timed out while reading the waveform.");
        return peaks;
    }

    const QByteArray pcm = process.readAllStandardOutput();
    const QByteArray errors = process.readAllStandardError();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        if (error)
            *error = processError(errors, QObject::tr("ffmpeg could not decode the waveform."));
        return peaks;
    }

    peaks.fill(0.0f, peakCount);
    const qint64 expectedSamples = std::max<qint64>(1, static_cast<qint64>(std::llround(
        duration * static_cast<double>(kWaveformSampleRate))));
    qint64 sampleIndex = 0;
    for (qsizetype i = 0; i + 1 < pcm.size(); i += 2) {
        const auto *bytes = reinterpret_cast<const unsigned char *>(pcm.constData() + i);
        const qint16 sample = static_cast<qint16>(bytes[0] | (bytes[1] << 8));
        const float magnitude = std::min(1.0f, static_cast<float>(std::abs(static_cast<int>(sample))) / 32768.0f);
        const qint64 bin = std::clamp<qint64>(sampleIndex * peakCount / expectedSamples, 0, peakCount - 1);
        peaks[static_cast<qsizetype>(bin)] = std::max(peaks.at(static_cast<qsizetype>(bin)), magnitude);
        ++sampleIndex;
    }
    return peaks;
}

AudioInfo inspect(const QString &path, int peakCount) {
    AudioInfo info = probe(path);
    if (!info.ok)
        return info;
    info.peaks = waveform(path, info.duration, peakCount, &info.waveformError);
    return info;
}

QStringList trimArgs(const QString &source, const QString &destination,
                     double start, double end, bool precise) {
    QStringList args {
        QStringLiteral("-nostdin"), QStringLiteral("-y"),
        QStringLiteral("-loglevel"), QStringLiteral("error"),
    };

    if (!precise) {
        // Input seeking plus stream copy is the fast path. The packet boundaries
        // of the codec determine the exact cut, which the UI discloses.
        args << QStringLiteral("-ss") << seconds(std::max(0.0, start))
             << QStringLiteral("-i") << source
             << QStringLiteral("-t") << seconds(std::max(0.0, end - start));
    } else {
        // Normalize timestamps before trimming so files with a non-zero start
        // time still use the same zero-based selection as the window.
        args << QStringLiteral("-i") << source;
    }

    args << QStringLiteral("-map") << QStringLiteral("0:a:0")
         << QStringLiteral("-vn") << QStringLiteral("-sn") << QStringLiteral("-dn");

    if (precise) {
        args << QStringLiteral("-af")
             << QStringLiteral("asetpts=PTS-STARTPTS,atrim=start=%1:end=%2,asetpts=PTS-STARTPTS")
                    .arg(seconds(std::max(0.0, start)), seconds(std::max(0.0, end)));
    } else {
        args << QStringLiteral("-c:a") << QStringLiteral("copy")
             << QStringLiteral("-avoid_negative_ts") << QStringLiteral("make_zero");
    }

    args << destination;
    return args;
}

bool exportFile(const QString &source, const QString &destination,
                double start, double end, bool precise, QString *error) {
    if (error)
        error->clear();
    auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };

    const QString sourcePath = QFileInfo(source).absoluteFilePath();
    const QString destinationPath = QFileInfo(destination).absoluteFilePath();
    if (!QFileInfo(sourcePath).isFile())
        return fail(QObject::tr("The source audio file does not exist."));
    if (QFileInfo(destinationPath).suffix().isEmpty())
        return fail(QObject::tr("Choose an output filename with an audio extension."));
    if (!std::isfinite(start) || !std::isfinite(end) || start < 0.0 || end <= start)
        return fail(QObject::tr("The selected audio range is invalid."));

    const QString canonicalSource = QFileInfo(sourcePath).canonicalFilePath();
    const QString canonicalDestination = QFileInfo(destinationPath).canonicalFilePath();
    if (samePath(sourcePath, destinationPath)
        || (!canonicalSource.isEmpty() && samePath(canonicalSource, canonicalDestination)))
        return fail(QObject::tr("The original file cannot be overwritten. Choose another destination."));

    const QString ffmpegBin = toolPath(QStringLiteral("ffmpeg"));
    if (ffmpegBin.isEmpty())
        return fail(QObject::tr("ffmpeg was not found on PATH. Install ffmpeg."));

    const QDir directory = QFileInfo(destinationPath).absoluteDir();
    QTemporaryDir temporary(directory.filePath(QStringLiteral(".audiocut-export-XXXXXX")));
    if (!temporary.isValid())
        return fail(temporary.errorString());

    // Keep the suffix: ffmpeg uses it to select the container and, in precise
    // mode, the default encoder. The temporary directory makes the final rename
    // atomic and leaves no partial export after a failure.
    const QString temporaryPath = temporary.filePath(
        QStringLiteral("export.") + QFileInfo(destinationPath).suffix());
    QProcess process;
    process.start(ffmpegBin, trimArgs(sourcePath, temporaryPath, start, end, precise));
    if (!process.waitForStarted(5000))
        return fail(process.errorString());
    if (!process.waitForFinished(kExportTimeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        return fail(QObject::tr("ffmpeg timed out while exporting the audio."));
    }

    const QByteArray errors = process.readAllStandardError();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return fail(processError(errors, QObject::tr("ffmpeg could not export the audio.")));
    if (!QFileInfo::exists(temporaryPath) || QFileInfo(temporaryPath).size() <= 0)
        return fail(QObject::tr("ffmpeg produced an empty audio file."));

#ifdef Q_OS_WIN
    const auto moved = MoveFileExW(
        reinterpret_cast<const wchar_t *>(temporaryPath.utf16()),
        reinterpret_cast<const wchar_t *>(destinationPath.utf16()),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!moved)
        return fail(QObject::tr("Could not move the exported file into place."));
#else
    const QByteArray from = QFile::encodeName(temporaryPath);
    const QByteArray to = QFile::encodeName(destinationPath);
    if (std::rename(from.constData(), to.constData()) != 0)
        return fail(QObject::tr("Could not move the exported file into place."));
#endif
    return true;
}

} // namespace ffmpeg
