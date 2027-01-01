#include "backend.h"

#include <QAudioOutput>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoopLocker>
#include <QFileInfo>
#include <QMediaPlayer>
#include <QPointer>
#include <QThreadPool>

#include <algorithm>
#include <cmath>

#include "filepicker.h"
#ifdef Q_OS_WIN
#include "winfilepicker.h"
#else
#include "portalfilepicker.h"
#endif

namespace {
constexpr double kMinimumSelection = 0.05;

FilePicker *createFilePicker() {
#ifdef Q_OS_WIN
    return new WinFilePicker();
#else
    return new PortalFilePicker();
#endif
}

bool samePath(const QString &a, const QString &b) {
#ifdef Q_OS_WIN
    return QString::compare(a, b, Qt::CaseInsensitive) == 0;
#else
    return a == b;
#endif
}

bool sameFile(const QString &a, const QString &b) {
    const QString absoluteA = QFileInfo(a).absoluteFilePath();
    const QString absoluteB = QFileInfo(b).absoluteFilePath();
    if (samePath(absoluteA, absoluteB))
        return true;
    const QString canonicalA = QFileInfo(a).canonicalFilePath();
    const QString canonicalB = QFileInfo(b).canonicalFilePath();
    return !canonicalA.isEmpty() && samePath(canonicalA, canonicalB);
}
}

Backend::Backend(QObject *parent)
    : Backend(createFilePicker(), true, parent) {}

Backend::Backend(FilePicker *filePicker, bool playbackEnabled, QObject *parent)
    : QObject(parent), m_filePicker(filePicker), m_playbackEnabled(playbackEnabled) {
    if (!m_filePicker)
        m_filePicker = createFilePicker();
    if (!m_filePicker->parent())
        m_filePicker->setParent(this);
    wireFilePicker();
}

Backend::~Backend() {
    if (m_player)
        m_player->stop();
}

QString Backend::fileName() const {
    return m_info.path.isEmpty() ? QString() : QFileInfo(m_info.path).fileName();
}

bool Backend::playing() const {
    return m_player && m_player->playbackState() == QMediaPlayer::PlayingState;
}

bool Backend::dirty() const {
    return hasAudio() && Selection{m_selectionStart, m_selectionEnd} != m_exported;
}

bool Backend::canExport() const {
    return hasAudio() && !m_busy && m_selectionEnd > m_selectionStart;
}

bool Backend::pathForUrl(const QUrl &url, QString *path) const {
    *path = url.toLocalFile();
    return url.isLocalFile() && url.host().isEmpty()
        && QDir::isAbsolutePath(*path) && !path->startsWith(QStringLiteral("//"));
}

void Backend::wireFilePicker() {
    connect(m_filePicker, &FilePicker::openSelected, this, [this](const QUrl &url) {
        load(url);
    });
    connect(m_filePicker, &FilePicker::exportSelected, this, [this](const QUrl &url) {
        exportTo(url);
    });
    connect(m_filePicker, &FilePicker::failed, this, [this](const QString &message) {
        setStatus(message);
        emit dialogError(message);
    });
}

void Backend::updateBusy() {
    const bool next = m_loading || m_exporting;
    if (m_busy == next)
        return;
    m_busy = next;
    emit busyChanged();
    emit changed();
}

void Backend::setStatus(const QString &status) {
    if (m_status == status)
        return;
    m_status = status;
    emit statusChanged();
}

void Backend::setPrecise(bool precise) {
    if (m_precise == precise || m_exporting)
        return;
    m_precise = precise;
    emit preciseChanged();
}

QUrl Backend::suggestedExportUrl() const {
    if (!hasAudio())
        return {};
    const QFileInfo source(m_info.path);
    const QString suffix = source.suffix();
    const QString base = source.completeBaseName().isEmpty() ? source.fileName() : source.completeBaseName();
    const QString name = base + QStringLiteral("_trimmed.") + (suffix.isEmpty() ? QStringLiteral("wav") : suffix);
    return QUrl::fromLocalFile(source.absoluteDir().filePath(name));
}

bool Backend::load(const QUrl &url) {
    if (m_busy)
        return false;
    QString path;
    if (!pathForUrl(url, &path)) {
        emit loadError(tr("Only local audio files can be opened."));
        return false;
    }
    if (!QFileInfo(path).isFile()) {
        emit loadError(tr("The audio file does not exist."));
        return false;
    }

    const quint64 generation = ++m_generation;
    m_loading = true;
    updateBusy();
    setStatus(tr("Reading audio…"));
    m_workLocker = std::make_unique<QEventLoopLocker>();

    const QPointer<Backend> guard(this);
    QThreadPool::globalInstance()->start([guard, generation, path] {
        const ffmpeg::AudioInfo info = ffmpeg::inspect(path);
        if (!QCoreApplication::instance())
            return;
        QMetaObject::invokeMethod(QCoreApplication::instance(), [guard, generation, info]() mutable {
            if (guard)
                guard->applyInfo(generation, info);
        }, Qt::QueuedConnection);
    });
    return true;
}

void Backend::applyInfo(quint64 generation, const ffmpeg::AudioInfo &info) {
    if (generation != m_generation)
        return;
    m_loading = false;
    m_workLocker.reset();
    updateBusy();

    if (!info.ok) {
        setStatus(info.error);
        emit loadError(info.error);
        return;
    }

    stopPlayer();
    m_info = info;
    m_source = QUrl::fromLocalFile(info.path);
    m_peaks.clear();
    m_peaks.reserve(info.peaks.size());
    for (const float peak : info.peaks)
        m_peaks.append(static_cast<double>(peak));
    m_position = 0.0;
    m_selectionStart = 0.0;
    m_selectionEnd = info.duration;
    m_exported = {0.0, info.duration};
    m_undo.clear();
    m_redo.clear();
    m_gesture = false;
    m_gestureRecorded = false;

    ensurePlayer();
    if (m_player)
        m_player->setSource(m_source);
    setStatus(info.waveformError.isEmpty() ? tr("Ready") : info.waveformError);
    emit changed();
    emit positionChanged();
    emit selectionChanged();
    emit historyChanged();
}

void Backend::openDialog() {
    if (!m_busy)
        m_filePicker->openAudio();
}

void Backend::exportDialog() {
    if (canExport())
        m_filePicker->exportAudio(suggestedExportUrl());
}

void Backend::exportTo(const QUrl &url) {
    if (!hasAudio() || m_selectionEnd <= m_selectionStart || m_busy) {
        emit exportFailed(tr("There is no audio selection to export."));
        return;
    }
    QString destination;
    if (!pathForUrl(url, &destination)) {
        emit exportFailed(tr("Only local files can be exported to."));
        return;
    }
    if (sameFile(m_info.path, destination)) {
        emit exportFailed(tr("The original file cannot be overwritten. Choose another destination."));
        return;
    }

    const quint64 generation = m_generation;
    const QString source = m_info.path;
    const double start = m_selectionStart;
    const double end = m_selectionEnd;
    const bool precise = m_precise;
    m_exporting = true;
    updateBusy();
    setStatus(tr("Exporting…"));
    m_workLocker = std::make_unique<QEventLoopLocker>();

    const QPointer<Backend> guard(this);
    QThreadPool::globalInstance()->start([guard, generation, source, destination, start, end, precise] {
        QString error;
        const bool ok = ffmpeg::exportFile(source, destination, start, end, precise, &error);
        if (!QCoreApplication::instance())
            return;
        QMetaObject::invokeMethod(QCoreApplication::instance(),
            [guard, generation, destination, ok, error]() mutable {
                if (guard)
                    guard->applyExport(generation, destination, ok, error);
            }, Qt::QueuedConnection);
    });
}

void Backend::applyExport(quint64 generation, const QString &destination,
                          bool ok, const QString &error) {
    if (generation != m_generation)
        return;
    m_exporting = false;
    m_workLocker.reset();
    updateBusy();
    if (ok) {
        m_exported = {m_selectionStart, m_selectionEnd};
        setStatus(tr("Saved %1").arg(destination));
        emit changed();
        emit exportDone(destination);
    } else {
        setStatus(error);
        emit exportFailed(error);
    }
}

void Backend::applySelection(double start, double end, bool recordHistory) {
    if (!hasAudio() || m_exporting)
        return;
    const double length = m_info.duration;
    const double minimum = std::min(kMinimumSelection, length);
    start = std::clamp(start, 0.0, length);
    end = std::clamp(end, 0.0, length);
    if (end < start)
        std::swap(start, end);
    if (end - start < minimum) {
        end = std::min(length, start + minimum);
        if (end - start < minimum)
            start = std::max(0.0, end - minimum);
    }

    const Selection next{start, end};
    const Selection current{m_selectionStart, m_selectionEnd};
    if (next == current)
        return;

    if (recordHistory && (!m_gesture || !m_gestureRecorded)) {
        m_undo.append(current);
        if (m_undo.size() > 100)
            m_undo.removeFirst();
        m_redo.clear();
        m_gestureRecorded = m_gesture;
    }

    if (m_player && m_player->playbackState() == QMediaPlayer::PlayingState)
        m_player->pause();
    m_selectionStart = start;
    m_selectionEnd = end;
    if (m_position < start || m_position > end) {
        m_position = start;
        if (m_player)
            m_player->setPosition(static_cast<qint64>(std::llround(start * 1000.0)));
        emit positionChanged();
    }
    emit selectionChanged();
    emit changed();
    if (recordHistory)
        emit historyChanged();
}

void Backend::setSelection(double start, double end) {
    applySelection(start, end, true);
}

void Backend::setSelectionStart(double value) {
    if (!hasAudio())
        return;
    const double minimum = std::min(kMinimumSelection, m_info.duration);
    applySelection(std::min(value, m_selectionEnd - minimum), m_selectionEnd, true);
}

void Backend::setSelectionEnd(double value) {
    if (!hasAudio())
        return;
    const double minimum = std::min(kMinimumSelection, m_info.duration);
    applySelection(m_selectionStart, std::max(value, m_selectionStart + minimum), true);
}

void Backend::beginSelectionGesture() {
    if (hasAudio() && !m_exporting) {
        m_gesture = true;
        m_gestureRecorded = false;
    }
}

void Backend::endSelectionGesture() {
    m_gesture = false;
    m_gestureRecorded = false;
}

void Backend::undo() {
    if (m_gesture || m_exporting || m_undo.isEmpty())
        return;
    const Selection current{m_selectionStart, m_selectionEnd};
    const Selection previous = m_undo.takeLast();
    m_redo.append(current);
    applySelection(previous.start, previous.end, false);
    emit historyChanged();
}

void Backend::redo() {
    if (m_gesture || m_exporting || m_redo.isEmpty())
        return;
    const Selection current{m_selectionStart, m_selectionEnd};
    const Selection next = m_redo.takeLast();
    m_undo.append(current);
    applySelection(next.start, next.end, false);
    emit historyChanged();
}

void Backend::seek(double seconds) {
    if (!hasAudio())
        return;
    seconds = std::clamp(seconds, 0.0, m_info.duration);
    if (m_player && (seconds < m_selectionStart || seconds > m_selectionEnd))
        m_player->pause();
    if (m_player && !m_exporting)
        m_player->setPosition(static_cast<qint64>(std::llround(seconds * 1000.0)));
    m_position = seconds;
    emit positionChanged();
}

void Backend::togglePlay() {
    if (!hasAudio() || m_busy || !m_player)
        return;
    if (playing()) {
        m_player->pause();
        return;
    }
    if (m_position < m_selectionStart || m_position >= m_selectionEnd - 0.001)
        seek(m_selectionStart);
    m_player->play();
}

void Backend::ensurePlayer() {
    if (!m_playbackEnabled || m_player)
        return;
    // Constructing Qt Multimedia probes the system's media backends. Do it only
    // after a file is opened, never during application startup.
    m_player = new QMediaPlayer(this);
    m_audioOutput = new QAudioOutput(this);
    m_player->setAudioOutput(m_audioOutput);

    connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 position) {
        m_position = std::clamp(position / 1000.0, 0.0, m_info.duration);
        emit positionChanged();
        if (m_player->playbackState() == QMediaPlayer::PlayingState
            && m_position >= m_selectionEnd - 0.0001) {
            m_player->pause();
            m_player->setPosition(static_cast<qint64>(std::llround(m_selectionEnd * 1000.0)));
        }
    });
    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState) {
        emit playingChanged();
    });
    connect(m_player, &QMediaPlayer::errorOccurred, this,
            [this](QMediaPlayer::Error, const QString &message) {
        if (!message.isEmpty())
            setStatus(message);
    });
}

void Backend::stopPlayer() {
    if (!m_player)
        return;
    m_player->stop();
    m_player->setSource(QUrl());
}
