#include "winfilepicker.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>

namespace {

QString audioFilter() {
    return QStringLiteral("%1 (*.wav *.mp3 *.flac *.ogg *.m4a *.aac *.wma);;%2 (*.*)")
        .arg(QObject::tr("Audio files"), QObject::tr("All files"));
}

QString initialDirectory(const QString &fallback) {
    if (!fallback.isEmpty())
        return fallback;
    const QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    return music.isEmpty() ? QDir::homePath() : music;
}

} // namespace

void WinFilePicker::openAudio() {
    const QString path = QFileDialog::getOpenFileName(
        nullptr, tr("Open Audio File"), initialDirectory(m_directory), audioFilter());
    if (path.isEmpty())
        return;
    m_directory = QFileInfo(path).absolutePath();
    emit openSelected(QUrl::fromLocalFile(path));
}

void WinFilePicker::exportAudio(const QUrl &suggestedUrl) {
    const QFileInfo target(suggestedUrl.toLocalFile());
    const QString directory = initialDirectory(target.absolutePath().isEmpty() ? m_directory : target.absolutePath());
    const QString suggested = directory + QDir::separator() + target.fileName();
    const QString path = QFileDialog::getSaveFileName(
        nullptr, tr("Export Audio File"), suggested, audioFilter());
    if (path.isEmpty())
        return;
    m_directory = QFileInfo(path).absolutePath();
    emit exportSelected(QUrl::fromLocalFile(path));
}
