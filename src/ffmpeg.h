#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// Thin, synchronous wrappers around ffmpeg/ffprobe. The GUI calls these from
// worker threads; the command-line frontend calls them directly.
namespace ffmpeg {

struct AudioInfo {
    QString path;
    double duration = 0.0; // seconds
    QString codec;
    int sampleRate = 0;
    int channels = 0;
    QList<float> peaks; // normalized absolute peaks, ready for a waveform
    bool ok = false;
    QString error;
    QString waveformError;
};

// Locate a tool on PATH; returns an empty string when it is unavailable.
QString toolPath(const QString &tool);

// Read the first audio stream and its duration without decoding the file.
AudioInfo probe(const QString &path);

// Decode a small mono PCM stream and reduce it to absolute peak values.
QList<float> waveform(const QString &path, double duration, int peakCount = 1200,
                      QString *error = nullptr);

// Probe and make the waveform in one background-job-friendly call.
AudioInfo inspect(const QString &path, int peakCount = 1200);

// Build an export command. Fast mode copies the compressed packets; precise
// mode normalizes timestamps, trims decoded samples and lets ffmpeg choose an
// encoder from the destination extension.
QStringList trimArgs(const QString &source, const QString &destination,
                     double start, double end, bool precise);

// Export through a temporary file beside the destination, then rename it into
// place. The source is never used as the destination.
bool exportFile(const QString &source, const QString &destination,
                double start, double end, bool precise, QString *error = nullptr);

} // namespace ffmpeg
