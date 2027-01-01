#pragma once

#include <QList>
#include <QObject>
#include <QUrl>
#include <QVariantList>

#include <memory>

#include "ffmpeg.h"

class QAudioOutput;
class QEventLoopLocker;
class QMediaPlayer;
class FilePicker;

// Owns the loaded audio, its selection and all slow work. QML only displays
// these properties and invokes the actions below.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QUrl source READ source NOTIFY changed)
    Q_PROPERTY(QString fileName READ fileName NOTIFY changed)
    Q_PROPERTY(double duration READ duration NOTIFY changed)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double selectionStart READ selectionStart NOTIFY selectionChanged)
    Q_PROPERTY(double selectionEnd READ selectionEnd NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList peaks READ peaks NOTIFY changed)
    Q_PROPERTY(bool hasAudio READ hasAudio NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY busyChanged)
    Q_PROPERTY(bool exporting READ exporting NOTIFY busyChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(bool precise READ precise WRITE setPrecise NOTIFY preciseChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(bool canExport READ canExport NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)

public:
    explicit Backend(QObject *parent = nullptr);
    explicit Backend(FilePicker *filePicker, bool playbackEnabled = true,
                     QObject *parent = nullptr);
    ~Backend() override;

    QUrl source() const { return m_source; }
    QString fileName() const;
    double duration() const { return m_info.duration; }
    double position() const { return m_position; }
    double selectionStart() const { return m_selectionStart; }
    double selectionEnd() const { return m_selectionEnd; }
    QVariantList peaks() const { return m_peaks; }
    bool hasAudio() const { return m_info.ok; }
    bool busy() const { return m_busy; }
    bool loading() const { return m_loading; }
    bool exporting() const { return m_exporting; }
    bool playing() const;
    bool precise() const { return m_precise; }
    bool dirty() const;
    bool canExport() const;
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QString status() const { return m_status; }

    void setPrecise(bool precise);
    QUrl suggestedExportUrl() const;

    Q_INVOKABLE bool load(const QUrl &url);
    Q_INVOKABLE void openDialog();
    Q_INVOKABLE void exportDialog();
    Q_INVOKABLE void exportTo(const QUrl &url);
    Q_INVOKABLE void setSelection(double start, double end);
    Q_INVOKABLE void setSelectionStart(double value);
    Q_INVOKABLE void setSelectionEnd(double value);
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void togglePlay();
    Q_INVOKABLE void beginSelectionGesture();
    Q_INVOKABLE void endSelectionGesture();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

signals:
    void changed();
    void positionChanged();
    void selectionChanged();
    void busyChanged();
    void playingChanged();
    void preciseChanged();
    void statusChanged();
    void historyChanged();
    void loadError(const QString &message);
    void exportDone(const QString &path);
    void exportFailed(const QString &message);
    void dialogError(const QString &message);

private:
    struct Selection {
        double start = 0.0;
        double end = 0.0;
        bool operator==(const Selection &other) const {
            return qAbs(start - other.start) < 0.00001 && qAbs(end - other.end) < 0.00001;
        }
        bool operator!=(const Selection &other) const { return !(*this == other); }
    };

    bool pathForUrl(const QUrl &url, QString *path) const;
    void wireFilePicker();
    void updateBusy();
    void setStatus(const QString &status);
    void applyInfo(quint64 generation, const ffmpeg::AudioInfo &info);
    void applyExport(quint64 generation, const QString &destination,
                     bool ok, const QString &error);
    void applySelection(double start, double end, bool recordHistory);
    void ensurePlayer();
    void stopPlayer();

    FilePicker *m_filePicker = nullptr;
    bool m_playbackEnabled = true;
    QMediaPlayer *m_player = nullptr;
    QAudioOutput *m_audioOutput = nullptr;
    ffmpeg::AudioInfo m_info;
    QUrl m_source;
    QVariantList m_peaks;
    double m_position = 0.0;
    double m_selectionStart = 0.0;
    double m_selectionEnd = 0.0;
    Selection m_exported;
    bool m_precise = false;
    bool m_busy = false;
    bool m_loading = false;
    bool m_exporting = false;
    QString m_status;
    quint64 m_generation = 0;
    std::unique_ptr<QEventLoopLocker> m_workLocker;
    QList<Selection> m_undo;
    QList<Selection> m_redo;
    bool m_gesture = false;
    bool m_gestureRecorded = false;
};
